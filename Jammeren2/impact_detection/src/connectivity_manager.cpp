#include "connectivity_manager.h"

namespace {

constexpr char kConfigPortalSsid[] = "ImpactDetector";
constexpr uint32_t kWifiReconnectTimeoutMs = 15000;
constexpr uint16_t kHttpTimeoutMs = 10000;

}  // namespace

ConnectivityManager *ConnectivityManager::s_instance = nullptr;

ConnectivityManager::ConnectivityManager()
    : m_apiBaseUrlParameter("api_base_url", "HTTP(S) API base URL", m_portalApiBaseUrl, kApiBaseUrlLength) {}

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

int ConnectivityManager::lastStatusCode() const {
  return m_lastStatusCode;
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
  m_lastStatusCode = 0;

  if (!isApiReady() || !method || !path) {
    return false;
  }

  const bool isGet = strcmp(method, "GET") == 0;
  const bool isPost = strcmp(method, "POST") == 0;
  if (!isGet && !isPost) {
    return false;
  }

  if (response) {
    response->clear();
  }

  String url;
  if (!buildUrl(path, url)) {
    return false;
  }

  HTTPClient *http = new HTTPClient();
  if (!http) {
    Serial.println(F("HTTP allocation failed"));
    return false;
  }

  http->setTimeout(kHttpTimeoutMs);
  // Keep the connection alive between requests so back-to-back impacts reuse the
  // open socket instead of opening (and TLS-handshaking) a fresh one each time.
  http->setReuse(true);

  const bool useTls = url.startsWith("https://");
  bool beginOk = false;
  if (useTls) {
    m_tlsClient.setBufferSizes(512, 512);
    m_tlsClient.setTimeout(kHttpTimeoutMs);
    m_tlsClient.setInsecure();
    // Resume the TLS session across requests: the first handshake pays the full
    // ~1-4 s cost on ESP8266, every subsequent one is an abbreviated handshake
    // (~100-300 ms). This is what stops the next impact from waiting seconds on
    // the previous request's send.
    m_tlsClient.setSession(&m_tlsSession);
    beginOk = http->begin(m_tlsClient, url);
  } else {
    m_plainClient.setTimeout(kHttpTimeoutMs);
    beginOk = http->begin(m_plainClient, url);
  }

  if (!beginOk) {
    Serial.println(F("HTTP begin failed"));
    delete http;
    return false;
  }

  int statusCode = -1;
  String responseBody;

  if (isGet) {
    if (m_config->accessToken[0] != '\0') {
      http->addHeader("Authorization", String("Bearer ") + m_config->accessToken);
    }
    statusCode = http->GET();
  } else if (isPost) {
    http->addHeader("Content-Type", "application/json");
    if (m_config->accessToken[0] != '\0') {
      http->addHeader("Authorization", String("Bearer ") + m_config->accessToken);
    }

    String payload;
    if (request) {
      payload.reserve(kPayloadLength);
      serializeJson(*request, payload);
    }
    statusCode = http->POST(payload);
  }

  if (statusCode > 0 && response) {
    responseBody = http->getString();
  }
  http->end();
  delete http;
  m_lastStatusCode = statusCode;

  if (statusCode < 200 || statusCode >= 300) {
    Serial.printf("HTTP %s %s failed: %d\n", method, path, statusCode);
    return false;
  }

  if (response && responseBody.length() > 0) {
    const DeserializationError error = deserializeJson(*response, responseBody);
    if (error) {
      Serial.printf("HTTP %s %s invalid JSON: %s\n", method, path, error.c_str());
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
