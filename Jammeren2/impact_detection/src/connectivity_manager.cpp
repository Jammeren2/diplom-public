#include "connectivity_manager.h"

namespace {

constexpr char kConfigPortalSsid[] = "ImpactDetector";
constexpr uint32_t kWifiReconnectTimeoutMs = 15000;
constexpr uint32_t kDefaultCredentialsTimeoutMs = 8000;  // быстро сдаёмся если "diplom" недоступен
constexpr uint16_t kHttpTimeoutMs = 10000;
constexpr uint32_t kLocalServerDurationMs = 30000;  // 30 сек локального веб-сервера
constexpr char kDefaultWifiSsid[] = "diplom";
constexpr char kDefaultWifiPassword[] = "CHANGE_ME";

}  // namespace

ConnectivityManager *ConnectivityManager::s_instance = nullptr;

ConnectivityManager::ConnectivityManager()
    : m_apiBaseUrlParameter("api_base_url", "HTTP(S) API base URL", m_portalApiBaseUrl, kApiBaseUrlLength) {}

void ConnectivityManager::begin(DeviceConfig &config, ConnectivityEvents &events) {
  m_config = &config;
  m_events = &events;
  s_instance = this;

  sanitizeConfig(*m_config);

  // Сохраняем текущие NVS credentials перед тем, как пробовать дефолтные
  const String currentSsid = WiFi.SSID();
  strncpy(m_savedSsid, currentSsid.c_str(), sizeof(m_savedSsid) - 1);
  m_savedSsid[sizeof(m_savedSsid) - 1] = '\0';
  const String currentPsk = WiFi.psk();
  strncpy(m_savedPsk, currentPsk.c_str(), sizeof(m_savedPsk) - 1);
  m_savedPsk[sizeof(m_savedPsk) - 1] = '\0';

  if (strcmp(m_savedSsid, kDefaultWifiSsid) == 0) {
    // NVS уже настроен на "diplom" — просто подключаемся
    m_usingDefaultCredentials = false;
    beginWifiConnectAttempt();
  } else {
    // Всегда сначала пробуем "diplom", не перезаписывая NVS
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.hostname(String("impact-") + String(ESP.getChipId(), HEX));
    WiFi.begin(kDefaultWifiSsid, kDefaultWifiPassword);
    m_wifiAttemptStartedAtMs = millis();
    m_wifiConnected = false;
    m_usingDefaultCredentials = true;
    Serial.println(F("Wi-Fi first attempt: diplom"));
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
  startLocalServer();
}

void ConnectivityManager::onWifiDisconnected() {
  if (!m_wifiConnected) {
    return;
  }

  m_wifiConnected = false;
  m_wifiAttemptStartedAtMs = 0;
  Serial.println(F("Wi-Fi disconnected"));
  stopLocalServer();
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

  // --- Фаза первой попытки с дефолтными credentials ---
  if (m_usingDefaultCredentials) {
    if (WiFi.status() == WL_CONNECTED) {
      // Успех — подключились к "diplom"
      WiFi.persistent(true);
      m_usingDefaultCredentials = false;
      onWifiConnected();
    } else if (millis() - m_wifiAttemptStartedAtMs >= kDefaultCredentialsTimeoutMs) {
      // "diplom" недоступен — пробуем сохранённые credentials
      WiFi.persistent(true);
      WiFi.disconnect(false);
      m_usingDefaultCredentials = false;
      if (strlen(m_savedSsid) > 0) {
        WiFi.mode(WIFI_STA);
        WiFi.hostname(String("impact-") + String(ESP.getChipId(), HEX));
        WiFi.begin(m_savedSsid, m_savedPsk);
        m_wifiAttemptStartedAtMs = millis();
        Serial.printf("Default Wi-Fi not found, trying saved: %s\n", m_savedSsid);
      } else {
        m_wifiAttemptStartedAtMs = 0;  // нет сохранённых — откроем портал
        Serial.println(F("Default Wi-Fi not found, no saved credentials"));
      }
    }
    return;
  }

  // Обработка локального веб-сервера
  if (m_localServerActive) {
    m_localServer.handleClient();
    if (millis() - m_localServerStartedAtMs >= kLocalServerDurationMs) {
      stopLocalServer();
    }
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
  http->setReuse(false);

  const bool useTls = url.startsWith("https://");
  bool beginOk = false;
  if (useTls) {
    m_tlsClient.setBufferSizes(512, 512);
    m_tlsClient.setTimeout(kHttpTimeoutMs);
    m_tlsClient.setInsecure();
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

void ConnectivityManager::setStatus(const ImpactStatusSnapshot &status) {
  m_status = status;
}

// ---------------------------------------------------------------------------
// Локальный веб-сервер
// ---------------------------------------------------------------------------

void ConnectivityManager::startLocalServer() {
  if (m_localServerActive) {
    return;
  }

  if (!m_localRoutesRegistered) {
    m_localServer.on("/", HTTP_GET, [this]() { handleLocalRoot(); });
    m_localServer.on("/status", HTTP_GET, [this]() { handleLocalStatus(); });
    m_localServer.on("/wifi", HTTP_POST, [this]() { handleLocalWifiUpdate(); });
    m_localRoutesRegistered = true;
  }

  m_localServer.begin();
  m_localServerActive = true;
  m_localServerStartedAtMs = millis();

  Serial.print(F("Local web server: http://"));
  Serial.print(WiFi.localIP());
  Serial.println(F("/ (30 sec)"));
}

void ConnectivityManager::stopLocalServer() {
  if (!m_localServerActive) {
    return;
  }

  m_localServer.stop();
  m_localServerActive = false;
  Serial.println(F("Local web server stopped"));
}

void ConnectivityManager::handleLocalRoot() {
  m_localServer.send(200, F("text/html; charset=utf-8"), buildLocalHtml());
}

void ConnectivityManager::handleLocalStatus() {
  m_localServer.send(200, F("application/json; charset=utf-8"), buildLocalStatusJson());
}

void ConnectivityManager::handleLocalWifiUpdate() {
  const String ssid = m_localServer.arg("ssid");
  const String password = m_localServer.arg("password");

  if (ssid.isEmpty()) {
    m_localServer.send(400, F("text/plain; charset=utf-8"), F("SSID is required"));
    return;
  }

  m_localServer.send(200, F("text/html; charset=utf-8"),
      F("<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>ImpactDetector</title>"
        "<style>body{font-family:sans-serif;padding:24px;background:#edf2f7;}"
        "main{max-width:480px;margin:0 auto;background:#fff;border-radius:16px;padding:24px;}</style>"
        "</head><body><main>"
        "<h2>Wi-Fi credentials saved</h2>"
        "<p>Device will reconnect with new settings&hellip;</p>"
        "</main></body></html>"));

  delay(300);
  WiFi.begin(ssid.c_str(), password.c_str());
  delay(200);
  ESP.restart();
}

String ConnectivityManager::buildLocalStatusJson() const {
  const uint32_t nowMs = millis();
  const uint32_t elapsed = nowMs - m_localServerStartedAtMs;
  const uint32_t remaining =
      elapsed < kLocalServerDurationMs ? (kLocalServerDurationMs - elapsed) / 1000 : 0;

  DynamicJsonDocument doc(512);
  doc["wifi_connected"] = m_wifiConnected;
  doc["ssid"] = WiFi.SSID();
  doc["ip"] = WiFi.localIP().toString();
  doc["rssi"] = WiFi.RSSI();
  doc["uptime_ms"] = m_status.uptimeMs;
  doc["accel_g"] = m_status.accelG;
  doc["temp_c"] = m_status.temperatureC;
  doc["vbat"] = m_status.batteryVoltage;
  doc["buzzer_enabled"] = m_status.buzzerEnabled;
  doc["imu_freq"] = m_status.imuFreqHz;
  doc["light_threshold_g"] = m_status.lightThresholdG;
  doc["strong_threshold_g"] = m_status.strongThresholdG;
  doc["server_remaining_s"] = remaining;

  String output;
  serializeJson(doc, output);
  return output;
}

String ConnectivityManager::buildLocalHtml() const {
  const uint32_t nowMs = millis();
  const uint32_t elapsed = nowMs - m_localServerStartedAtMs;
  const uint32_t remaining =
      elapsed < kLocalServerDurationMs ? (kLocalServerDurationMs - elapsed) / 1000 : 0;

  String html;
  html.reserve(3072);
  html += F(
      "<!doctype html><html><head><meta charset='utf-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>ImpactDetector</title>"
      "<style>"
      "body{font-family:Segoe UI,Arial,sans-serif;margin:0;padding:24px;background:#edf2f7;color:#12212f;}"
      "main{max-width:700px;margin:0 auto;background:#fff;border-radius:18px;padding:24px;"
      "box-shadow:0 20px 60px rgba(0,0,0,.08);}"
      "h1{margin:0 0 16px;font-size:26px;}h2{margin:24px 0 10px;font-size:17px;}"
      ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:10px;}"
      ".card{background:#f7fafc;border:1px solid #d7e0ea;border-radius:12px;padding:10px 12px;}"
      "label{display:block;font-weight:600;margin:10px 0 5px;}"
      "input{width:100%;box-sizing:border-box;padding:9px 11px;border:1px solid #b9c7d6;border-radius:9px;}"
      "button{margin-top:12px;background:#0f6cbd;color:#fff;border:0;border-radius:9px;"
      "padding:10px 16px;font-weight:700;cursor:pointer;}"
      "form{margin:0;}small{color:#516173;}code{background:#eef4fb;padding:2px 6px;border-radius:6px;}"
      ".warn{color:#c05621;font-weight:600;}"
      "</style>"
      "<meta http-equiv='refresh' content='5'>") ;
  html += F("</head><body><main>");
  html += F("<h1>ImpactDetector</h1>");
  html += F("<p class='warn'>Сервер доступен ещё <span id='t'>");
  html += String(remaining);
  html += F("</span> сек. <small>Страница обновляется каждые 5 с.</small></p>");

  html += F("<h2>Сеть</h2><div class='grid'>");
  html += "<div class='card'><strong>SSID</strong><br>" + escapeHtml(WiFi.SSID()) + "</div>";
  html += "<div class='card'><strong>IP адрес</strong><br>" + WiFi.localIP().toString() + "</div>";
  html += "<div class='card'><strong>RSSI</strong><br>" + String(WiFi.RSSI()) + " dBm</div>";
  html += F("</div>");

  html += F("<h2>Статистика</h2><div class='grid'>");
  html += "<div class='card'><strong>Ускорение</strong><br>" + String(m_status.accelG, 3) + " g</div>";
  html += "<div class='card'><strong>Температура</strong><br>" + String(m_status.temperatureC, 1) + " &deg;C</div>";
  html += "<div class='card'><strong>Батарея</strong><br>" + String(m_status.batteryVoltage, 2) + " V</div>";
  html += "<div class='card'><strong>Uptime</strong><br>" + String(m_status.uptimeMs / 1000) + " с</div>";
  html += "</div>";

  html += F("<h2>Конфигурация IMU</h2><div class='grid'>");
  html += "<div class='card'><strong>Частота IMU</strong><br>" + String(m_status.imuFreqHz) + " Гц</div>";
  html += "<div class='card'><strong>Порог лёгкого</strong><br>" + String(m_status.lightThresholdG, 2) + " g</div>";
  html += "<div class='card'><strong>Порог сильного</strong><br>" + String(m_status.strongThresholdG, 2) + " g</div>";
  html += "<div class='card'><strong>Зуммер</strong><br>";
  html += m_status.buzzerEnabled ? "включён" : "выключен";
  html += "</div></div>";

  html += F("<h2>Сменить Wi-Fi</h2>"
            "<form method='post' action='/wifi'>"
            "<label for='ssid'>SSID</label>"
            "<input id='ssid' name='ssid' required>"
            "<label for='password'>Пароль</label>"
            "<input id='password' name='password' type='password'>"
            "<button type='submit'>Сохранить и перезагрузить</button>"
            "</form>");

  html += F("<p><small>JSON статус: <code>GET /status</code></small></p>");
  html += F("</main></body></html>");
  return html;
}

String ConnectivityManager::escapeHtml(const String &value) {
  String escaped = value;
  escaped.replace("&", "&amp;");
  escaped.replace("<", "&lt;");
  escaped.replace(">", "&gt;");
  escaped.replace("\"", "&quot;");
  escaped.replace("'", "&#39;");
  return escaped;
}
