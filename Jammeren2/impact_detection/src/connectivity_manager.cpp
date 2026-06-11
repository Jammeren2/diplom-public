#include "connectivity_manager.h"

namespace {

constexpr char kConfigPortalSsid[] = "ImpactDetector";
constexpr uint32_t kWifiReconnectTimeoutMs = 15000;
constexpr uint16_t kHttpTimeoutMs = 10000;

// Default Wi-Fi networks tried (in order) on a device without an NVS-saved network.
// Each one gets kWifiReconnectTimeoutMs to associate; if none succeed the device falls
// back to the WiFiManager portal. Add/edit entries here to change the defaults.
struct WifiCredential {
  const char *ssid;
  const char *password;
};

constexpr WifiCredential kDefaultNetworks[] = {
    {"diplom", "CHANGE_ME"},
    {"WIFI_SSID", "CHANGE_ME"},
};
constexpr size_t kDefaultNetworkCount = sizeof(kDefaultNetworks) / sizeof(kDefaultNetworks[0]);

// 24-bit stable id derived from the eFuse MAC, the ESP32 analogue of the ESP8266
// ESP.getChipId().
uint32_t chipId() {
  return static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFULL);
}

}  // namespace

ConnectivityManager *ConnectivityManager::s_instance = nullptr;

ConnectivityManager::ConnectivityManager()
    : m_apiBaseUrlParameter("api_base_url", "HTTP(S) API base URL", m_portalApiBaseUrl, kApiBaseUrlLength) {}

void ConnectivityManager::begin(DeviceConfig &config, ConnectivityEvents &events) {
  m_config = &config;
  m_events = &events;
  s_instance = this;

  sanitizeConfig(*m_config);

  // Always try to connect first (saved network, or the compiled-in default), and only
  // fall back to the portal if that attempt times out in handleWifi(). The portal is
  // never raised up front, so a device with valid default credentials joins Wi-Fi on
  // its own without anyone touching the captive portal.
  beginWifiConnectAttempt();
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
  const String hostname = String("impact-") + String(chipId(), HEX);
  WiFi.setHostname(hostname.c_str());

  // Work around a common ESP32-C3 (Arduino core 2.x) failure mode where the station
  // gets stuck re-authenticating (Reason 2 AUTH_EXPIRE) on an otherwise reachable AP:
  //  - drop any lingering association before re-issuing begin();
  //  - keep the radio fully awake (modem sleep can corrupt the 4-way handshake);
  //  - lower the minimum accepted security so WPA/WPA2-mixed APs are not rejected.
  WiFi.disconnect(false, false);
  WiFi.setSleep(false);
  WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
  // ESP32-C3 Super Mini boards have a weak/dirty RF front-end; at full TX power the
  // association flaps with intermittent AUTH_EXPIRE even on a strong AP. Lowering TX
  // power is the well-known stability fix for this board.
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  // Try the compiled-in defaults first (authoritative known-good credentials), then
  // any network saved in NVS, then fall back to the portal. Defaults go first so a
  // stale/wrong password left in NVS by a previous portal session cannot mask them.
  if (m_defaultNetworkIndex < kDefaultNetworkCount) {
    const WifiCredential &network = kDefaultNetworks[m_defaultNetworkIndex];
    ++m_defaultNetworkIndex;
    WiFi.begin(network.ssid, network.password);
    Serial.print(F("Attempting Wi-Fi connection (default network "));
    Serial.print(network.ssid);
    Serial.println(F(")"));
  } else if (!m_triedSaved && m_wifiManager.getWiFiIsSaved()) {
    m_triedSaved = true;
    WiFi.begin();  // reconnect using the credentials stored in NVS
    Serial.println(F("Attempting Wi-Fi connection (saved network)"));
  } else {
    // Every default and the saved network exhausted -> fall back to the portal.
    startWifiPortal();
    return;
  }

  m_wifiAttemptStartedAtMs = millis();
  m_wifiConnected = false;
}

void ConnectivityManager::onWifiConnected() {
  m_wifiConnected = true;
  m_wifiAttemptStartedAtMs = 0;
  // Reset the attempt cursor so a future disconnect retries saved -> defaults -> portal
  // from the top instead of jumping straight to the portal.
  m_triedSaved = false;
  m_defaultNetworkIndex = 0;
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

  if (m_wifiAttemptStartedAtMs == 0) {
    beginWifiConnectAttempt();
    return;
  }

  if (millis() - m_wifiAttemptStartedAtMs >= kWifiReconnectTimeoutMs) {
    // Current attempt timed out: move on to the next default network, or to the
    // portal once the list is exhausted.
    beginWifiConnectAttempt();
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

  // Use a fresh client per request (the proven AirSensors pattern). A reused TLS
  // client leaves a stale socket behind and the next connect fails with
  // "Bad file number" / connection refused. The FreeRTOS split already keeps the
  // buzzer/LED smooth, so paying for a fresh handshake each time is fine here.
  const bool useTls = url.startsWith("https://");
  WiFiClientSecure tlsClient;
  WiFiClient plainClient;
  WiFiClient *client;
  if (useTls) {
    // Skip certificate validation (the backend uses a self-managed cert in this
    // project), exactly as the AirSensors firmware does against the same server.
    tlsClient.setInsecure();
    // Bound the TLS handshake. The default is 120 s, so on a network where the path
    // to the backend stalls mid-handshake (CGNAT, transparent proxy, odd routing) the
    // network task would block for ~2 minutes and the device looks frozen. A short
    // handshake timeout makes such a request fail fast and retry.
    tlsClient.setHandshakeTimeout(8);
    client = &tlsClient;
  } else {
    client = &plainClient;
  }

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);

  if (!http.begin(*client, url)) {
    Serial.println(F("HTTP begin failed"));
    return false;
  }

  int statusCode = -1;
  String responseBody;

  if (isGet) {
    if (m_config->accessToken[0] != '\0') {
      http.addHeader("Authorization", String("Bearer ") + m_config->accessToken);
    }
    statusCode = http.GET();
  } else if (isPost) {
    http.addHeader("Content-Type", "application/json");
    if (m_config->accessToken[0] != '\0') {
      http.addHeader("Authorization", String("Bearer ") + m_config->accessToken);
    }

    String payload;
    if (request) {
      payload.reserve(kPayloadLength);
      serializeJson(*request, payload);
    }
    statusCode = http.POST(payload);
  }

  if (statusCode > 0 && response) {
    responseBody = http.getString();
  }
  http.end();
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
