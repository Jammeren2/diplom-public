#include "connectivity_manager.h"

namespace {

constexpr char kConfigPortalSsid[] = "ImpactDetector";
constexpr uint32_t kWifiReconnectTimeoutMs = 15000;
constexpr uint16_t kHttpTimeoutMs = 8000;

}  // namespace

ConnectivityManager *ConnectivityManager::s_instance = nullptr;

ConnectivityManager::ConnectivityManager()
    : m_apiBaseUrlParameter("api_base_url", "HTTPS API base URL", m_portalApiBaseUrl, kApiBaseUrlLength) {}

void ConnectivityManager::begin(DeviceConfig &config, ConnectivityEvents &events) {
  m_config = &config;
  m_events = &events;
  s_instance = this;

  sanitizeConfig(*m_config);

  if (WiFi.SSID().length() == 0) {
    startWifiPortal();
  } else {
    beginWifiConnectAttempt();
  }
}

void ConnectivityManager::loop() {
  handleWifi();
}

bool ConnectivityManager::isWifiWaiting() const {
  return m_wifiPortalActive || !m_wifiConnected;
}

bool ConnectivityManager::isApiReady() const {
  return m_wifiConnected && !m_wifiPortalActive && WiFi.status() == WL_CONNECTED;
}

int ConnectivityManager::wifiRssi() const {
  return WiFi.RSSI();
}

bool ConnectivityManager::getJson(const char *path, JsonDocument &response) {
  return requestJson("GET", path, nullptr, &response);
}

bool ConnectivityManager::postJson(const char *path, JsonDocument &request, JsonDocument *response) {
  return requestJson("POST", path, &request, response);
}

void ConnectivityManager::portalConfigCallback() {
  if (s_instance) {
    s_instance->m_portalConfigDirty = true;
  }
}

void ConnectivityManager::attachPortalParametersIfNeeded() {
  if (m_portalParametersAttached) {
    return;
  }

  m_wifiManager.setConfigPortalBlocking(false);
  m_wifiManager.setSaveConfigCallback(ConnectivityManager::portalConfigCallback);
  m_wifiManager.setSaveParamsCallback(ConnectivityManager::portalConfigCallback);
  m_wifiManager.setBreakAfterConfig(true);
  m_wifiManager.addParameter(&m_apiBaseUrlParameter);
  m_portalParametersAttached = true;
}

void ConnectivityManager::syncPortalBuffersFromConfig() {
  copyCString(m_portalApiBaseUrl, m_config->apiBaseUrl);
}

void ConnectivityManager::applyPortalBuffersToConfig() {
  copyCString(m_config->apiBaseUrl, m_portalApiBaseUrl);
  sanitizeConfig(*m_config);
}

void ConnectivityManager::startWifiPortal() {
  attachPortalParametersIfNeeded();
  syncPortalBuffersFromConfig();
  m_portalConfigDirty = false;
  m_portalShouldCloseOnConnect = false;
  m_wifiPortalActive = true;
  Serial.println(F("Starting WiFiManager portal"));
  m_wifiManager.startConfigPortal(kConfigPortalSsid);
}

void ConnectivityManager::beginWifiConnectAttempt() {
  WiFi.mode(WIFI_STA);
  const String hostname = String("impact-") + String(ESP.getChipId(), HEX);
  WiFi.hostname(hostname);
  WiFi.begin();
  m_wifiAttemptStartedAtMs = millis();
  m_wifiConnected = false;
  Serial.println(F("Attempting Wi-Fi connection"));
}

void ConnectivityManager::onWifiConnected() {
  m_wifiConnected = true;
  m_wifiAttemptStartedAtMs = 0;
  Serial.print(F("Wi-Fi connected: "));
  Serial.println(WiFi.localIP());
}

void ConnectivityManager::onWifiDisconnected() {
  if (!m_wifiConnected) {
    return;
  }

  m_wifiConnected = false;
  m_wifiAttemptStartedAtMs = 0;
  Serial.println(F("Wi-Fi disconnected"));
}

void ConnectivityManager::handleWifi() {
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

  if (WiFi.SSID().length() == 0) {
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

bool ConnectivityManager::requestJson(const char *method, const char *path, JsonDocument *request, JsonDocument *response) {
  if (!isApiReady() || !method || !path) {
    return false;
  }

  if (response) {
    response->clear();
  }

  String url;
  if (!buildUrl(path, url)) {
    return false;
  }

  m_tlsClient.setBufferSizes(512, 512);
  m_tlsClient.setInsecure();

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);

  if (!http.begin(m_tlsClient, url)) {
    Serial.println(F("HTTPS begin failed"));
    return false;
  }

  int statusCode = -1;
  String responseBody;

  if (strcmp(method, "GET") == 0) {
    statusCode = http.GET();
  } else if (strcmp(method, "POST") == 0) {
    http.addHeader("Content-Type", "application/json");

    String payload;
    if (request) {
      serializeJson(*request, payload);
    }
    statusCode = http.POST(payload);
  } else {
    http.end();
    return false;
  }

  if (statusCode > 0) {
    responseBody = http.getString();
  }
  http.end();

  if (statusCode < 200 || statusCode >= 300) {
    Serial.printf("HTTPS %s %s failed: %d\n", method, path, statusCode);
    return false;
  }

  if (response && responseBody.length() > 0) {
    const DeserializationError error = deserializeJson(*response, responseBody);
    if (error) {
      Serial.printf("HTTPS %s %s invalid JSON: %s\n", method, path, error.c_str());
      response->clear();
      return false;
    }
  }

  return true;
}

bool ConnectivityManager::buildUrl(const char *path, String &url) const {
  if (!m_config || !path || path[0] == '\0') {
    return false;
  }

  url = m_config->apiBaseUrl;
  if (url.isEmpty()) {
    return false;
  }

  if (path[0] != '/') {
    url += '/';
  }
  url += path;
  return true;
}
