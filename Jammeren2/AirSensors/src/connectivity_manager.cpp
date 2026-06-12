#include "connectivity_manager.h"

#include <ArduinoJson.h>
#include <WiFi.h>

namespace {

constexpr uint32_t kSetupWindowMs = 180000;
constexpr uint32_t kStationConnectTimeoutMs = 20000;
constexpr uint32_t kStationReconnectIntervalMs = 15000;
constexpr uint32_t kDefaultConnectTimeoutMs = 10000;

// Default Wi-Fi networks tried (in order) before falling back to portal-saved
// credentials. Each gets kDefaultConnectTimeoutMs to associate. Edit this list to
// change the defaults.
struct WifiCredential {
  const char *ssid;
  const char *password;
};

constexpr WifiCredential kDefaultNetworks[] = {
    {"diplom", "CHANGE_ME"},
    {"WIFI_SSID", "CHANGE_ME"},
};
constexpr size_t kDefaultNetworkCount = sizeof(kDefaultNetworks) / sizeof(kDefaultNetworks[0]);

// ESP32-C3 Super Mini boards have a weak RF front-end; at full TX power the
// association flaps with intermittent AUTH_EXPIRE even on a strong AP. Lowering TX
// power and disabling modem sleep is the stability fix for this board.
void applyRobustStationSettings() {
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
}

String chipSuffix() {
  const uint64_t chipId = ESP.getEfuseMac();
  char buffer[5];
  snprintf(buffer, sizeof(buffer), "%04X", static_cast<unsigned int>(chipId & 0xFFFF));
  return String(buffer);
}

}  // namespace

void ConnectivityManager::begin(DeviceConfig &config) {
  m_config = &config;
  sanitizeConfig(*m_config);

  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);

  m_setupWindowStartedAtMs = millis();
  m_accessPointSsid = "AirSensor-Setup-" + chipSuffix();

  ensureSetupPortal();

  // Always prefer the default network first; fall back to stored credentials below.
  startDefaultConnection(m_setupWindowStartedAtMs);
}

void ConnectivityManager::loop(uint32_t nowMs) {
  if (m_serverActive) {
    m_server.handleClient();
  }

  if (m_reconnectRequested) {
    restartStationConnection(nowMs);
  }

  const wl_status_t wifiStatus = WiFi.status();
  if (wifiStatus == WL_CONNECTED) {
    if (!m_stationConnected) {
      Serial.printf("WiFi connected to '%s' (%s), IP %s\n", WiFi.SSID().c_str(),
                    m_wifiPhase == WifiPhase::Default ? "default" : "stored",
                    WiFi.localIP().toString().c_str());
      // Reset the default cursor so a future disconnect retries from the first
      // default network instead of continuing mid-list.
      m_defaultNetworkIndex = 0;
    }
    m_stationConnected = true;
    m_state = State::Connected;
  } else {
    if (m_stationConnected) {
      Serial.println(F("Wi-Fi disconnected"));
    }
    m_stationConnected = false;

    driveStationConnection(nowMs);

    if (nowMs - m_setupWindowStartedAtMs >= kSetupWindowMs) {
      m_state = State::SoftApFallback;
    } else {
      m_state = State::Connecting;
    }
  }

  if (isSetupWindowOpen(nowMs) || !m_stationConnected) {
    ensureSetupPortal();
  } else if (m_stationConnected) {
    stopSetupPortal();
  }
}

void ConnectivityManager::setPortalStatus(const PortalStatusSnapshot &status) {
  m_portalStatus = status;
}

bool ConnectivityManager::isStationConnected() const {
  return m_stationConnected;
}

bool ConnectivityManager::isFallbackMode() const {
  return m_state == State::SoftApFallback;
}

bool ConnectivityManager::isAccessPointActive() const {
  return m_accessPointActive;
}

bool ConnectivityManager::isSetupWindowOpen(uint32_t nowMs) const {
  return nowMs - m_setupWindowStartedAtMs < kSetupWindowMs;
}

bool ConnectivityManager::consumeConfigChanged() {
  const bool result = m_configChanged;
  m_configChanged = false;
  return result;
}

bool ConnectivityManager::consumeReconnectRequested() {
  const bool result = m_reconnectRequested;
  m_reconnectRequested = false;
  return result;
}

int ConnectivityManager::rssi() const {
  return m_stationConnected ? WiFi.RSSI() : 0;
}

IPAddress ConnectivityManager::stationIp() const {
  return WiFi.localIP();
}

IPAddress ConnectivityManager::accessPointIp() const {
  return WiFi.softAPIP();
}

String ConnectivityManager::stationSsid() const {
  if (m_stationConnected) {
    return WiFi.SSID();
  }
  return m_config ? m_config->wifiSsid : String();
}

String ConnectivityManager::accessPointSsid() const {
  return m_accessPointSsid;
}

const char *ConnectivityManager::stateLabel() const {
  switch (m_state) {
    case State::Idle:
      return "idle";
    case State::Connecting:
      return "connecting";
    case State::Connected:
      return "connected";
    case State::SoftApFallback:
      return "softap_fallback";
    default:
      return "unknown";
  }
}

void ConnectivityManager::ensureSetupPortal() {
  if (m_accessPointActive) {
    return;
  }

  WiFi.mode(hasWifiCredentials(*m_config) ? WIFI_AP_STA : WIFI_AP);
  if (!WiFi.softAP(m_accessPointSsid.c_str())) {
    Serial.println(F("SoftAP start failed"));
    return;
  }

  m_accessPointActive = true;
  Serial.print(F("SoftAP started: "));
  Serial.print(m_accessPointSsid);
  Serial.print(F(" @ "));
  Serial.println(WiFi.softAPIP());

  if (!m_routesRegistered) {
    m_server.on("/", HTTP_GET, [this]() { handleRoot(); });
    m_server.on("/status", HTTP_GET, [this]() { handleStatus(); });
    m_server.on("/wifi", HTTP_POST, [this]() { handleWifiUpdate(); });
    m_server.on("/reconnect", HTTP_POST, [this]() { handleReconnect(); });
    m_routesRegistered = true;
  }

  if (!m_serverActive) {
    m_server.begin();
    m_serverActive = true;
  }
}

void ConnectivityManager::stopSetupPortal() {
  if (m_serverActive) {
    m_server.stop();
    m_serverActive = false;
  }

  if (m_accessPointActive) {
    WiFi.softAPdisconnect(true);
    m_accessPointActive = false;
  }

  WiFi.mode(WIFI_STA);
}

void ConnectivityManager::startDefaultConnection(uint32_t nowMs) {
  if (m_defaultNetworkIndex >= kDefaultNetworkCount) {
    m_defaultNetworkIndex = 0;  // wrap around when looping back to the defaults
  }

  const WifiCredential &network = kDefaultNetworks[m_defaultNetworkIndex];
  ++m_defaultNetworkIndex;

  WiFi.mode(m_accessPointActive ? WIFI_AP_STA : WIFI_STA);
  applyRobustStationSettings();
  WiFi.begin(network.ssid, network.password);
  m_wifiPhase = WifiPhase::Default;
  m_lastConnectAttemptAtMs = nowMs;
  m_state = State::Connecting;

  Serial.printf("WiFi: trying default SSID '%s'\n", network.ssid);
}

void ConnectivityManager::startStationConnection(uint32_t nowMs) {
  if (!m_config || !hasWifiCredentials(*m_config)) {
    return;
  }

  WiFi.mode(m_accessPointActive ? WIFI_AP_STA : WIFI_STA);
  applyRobustStationSettings();
  WiFi.begin(m_config->wifiSsid.c_str(), m_config->wifiPassword.c_str());
  m_wifiPhase = WifiPhase::Stored;
  m_lastConnectAttemptAtMs = nowMs;
  m_state = State::Connecting;

  Serial.print(F("WiFi: defaults unavailable, falling back to stored SSID: "));
  Serial.println(m_config->wifiSsid);
}

void ConnectivityManager::driveStationConnection(uint32_t nowMs) {
  if (m_lastConnectAttemptAtMs == 0) {
    startDefaultConnection(nowMs);
    return;
  }

  const uint32_t elapsed = nowMs - m_lastConnectAttemptAtMs;

  if (m_wifiPhase == WifiPhase::Default) {
    if (elapsed >= kDefaultConnectTimeoutMs) {
      if (m_defaultNetworkIndex < kDefaultNetworkCount) {
        startDefaultConnection(nowMs);  // current default unreachable → next default
      } else if (hasWifiCredentials(*m_config)) {
        startStationConnection(nowMs);  // all defaults exhausted → stored creds
      } else if (elapsed >= kStationReconnectIntervalMs) {
        m_defaultNetworkIndex = 0;
        startDefaultConnection(nowMs);  // no stored creds — loop the defaults again
      }
    }
    return;
  }

  // Stored phase: if it also times out, cycle back to prefer the defaults again.
  if (elapsed >= kStationConnectTimeoutMs) {
    m_defaultNetworkIndex = 0;
    startDefaultConnection(nowMs);
  }
}

void ConnectivityManager::restartStationConnection(uint32_t nowMs) {
  if (!m_config) {
    return;
  }

  WiFi.disconnect(true, true);
  delay(50);
  startStationConnection(nowMs);
}

void ConnectivityManager::handleRoot() {
  m_server.send(200, "text/html; charset=utf-8", buildHtmlPage(millis()));
}

void ConnectivityManager::handleStatus() {
  m_server.send(200, "application/json; charset=utf-8", buildStatusJson(millis()));
}

void ConnectivityManager::handleWifiUpdate() {
  if (!m_config) {
    m_server.send(500, "text/plain", "Configuration is not available");
    return;
  }

  const String ssid = m_server.arg("ssid");
  const String password = m_server.arg("password");
  const String apiBaseUrl = m_server.arg("api_base_url");

  if (ssid.isEmpty()) {
    m_server.send(400, "text/plain", "SSID is required");
    return;
  }

  const String previousClaimHash = computeLegacyHardwareHash(m_config->wifiSsid, m_config->wifiPassword.length());
  m_config->wifiSsid = ssid;
  m_config->wifiPassword = password;
  if (apiBaseUrl.length() > 0) {
    m_config->apiBaseUrl = apiBaseUrl;
  }

  sanitizeConfig(*m_config);

  const String nextClaimHash = computeLegacyHardwareHash(m_config->wifiSsid, m_config->wifiPassword.length());
  if (!m_config->deviceClaimed && previousClaimHash != nextClaimHash) {
    m_config->deviceUuid = "";
    m_config->accessToken = "";
    m_config->accessTokenExpiresInSec = 0;
    m_config->accessTokenIssuedAtMs = 0;
    m_config->registeredHardwareHash = "";
  }

  m_configChanged = true;
  m_reconnectRequested = true;

  m_server.send(200, "text/plain; charset=utf-8", "Wi-Fi settings saved. Reconnect started.");
}

void ConnectivityManager::handleReconnect() {
  m_reconnectRequested = true;
  m_server.send(200, "text/plain; charset=utf-8", "Reconnect requested.");
}

String ConnectivityManager::buildStatusJson(uint32_t nowMs) const {
  DynamicJsonDocument document(1024);
  document["state"] = stateLabel();
  document["setup_window_open"] = isSetupWindowOpen(nowMs);
  document["setup_window_remaining_s"] =
      isSetupWindowOpen(nowMs) ? (kSetupWindowMs - (nowMs - m_setupWindowStartedAtMs)) / 1000 : 0;
  document["station_connected"] = m_stationConnected;
  document["ap_active"] = m_accessPointActive;
  document["station_ssid"] = m_stationConnected ? WiFi.SSID() : (m_config ? m_config->wifiSsid : String());
  document["station_ip"] = m_stationConnected ? WiFi.localIP().toString() : "";
  document["ap_ssid"] = m_accessPointSsid;
  document["ap_ip"] = m_accessPointActive ? WiFi.softAPIP().toString() : "";
  document["api_base_url"] = m_config ? m_config->apiBaseUrl : "";
  document["device_uuid"] = m_portalStatus.deviceUuid;
  document["token_present"] = m_portalStatus.accessTokenPresent;
  document["env_sensor_ok"] = m_portalStatus.bme280Ok;
  document["bme280_ok"] = m_portalStatus.bme280Ok;
  document["scd30_ok"] = m_portalStatus.scd30Ok;
  document["measurement_ready"] = m_portalStatus.measurementReady;
  document["buzzer_enabled"] = m_portalStatus.buzzerEnabled;
  document["co2_alarm_enabled"] = m_portalStatus.co2AlarmEnabled;
  document["co2_alarm_ppm"] = m_portalStatus.co2AlarmPpm;
  document["has_battery"] = m_portalStatus.hasBattery;
  if (m_portalStatus.hasBattery && !isnan(m_portalStatus.batteryVoltage)) {
    document["battery_v"] = m_portalStatus.batteryVoltage;
  }
  if (m_portalStatus.hasBattery && m_portalStatus.batteryPercent >= 0) {
    document["battery_pct"] = m_portalStatus.batteryPercent;
  }
  document["backend_error"] = m_portalStatus.backendError;
  document["app_state"] = m_portalStatus.appState;
  document["uptime_ms"] = m_portalStatus.uptimeMs;

  String output;
  serializeJson(document, output);
  return output;
}

String ConnectivityManager::buildHtmlPage(uint32_t nowMs) const {
  const uint32_t remainingSetupSeconds =
      isSetupWindowOpen(nowMs) ? (kSetupWindowMs - (nowMs - m_setupWindowStartedAtMs)) / 1000 : 0;

  String html;
  html.reserve(4096);
  html += F(
      "<!doctype html><html><head><meta charset='utf-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>AirSensor Setup</title>"
      "<style>"
      "body{font-family:Segoe UI,Arial,sans-serif;margin:0;padding:24px;background:#edf2f7;color:#12212f;}"
      "main{max-width:760px;margin:0 auto;background:#fff;border-radius:18px;padding:24px;box-shadow:0 20px 60px rgba(0,0,0,.08);}"
      "h1{margin:0 0 16px;font-size:28px;}h2{margin:24px 0 12px;font-size:18px;}"
      ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;}"
      ".card{background:#f7fafc;border:1px solid #d7e0ea;border-radius:12px;padding:12px;}"
      "label{display:block;font-weight:600;margin:12px 0 6px;}input{width:100%;box-sizing:border-box;padding:10px 12px;border:1px solid #b9c7d6;border-radius:10px;}"
      "button{margin-top:14px;background:#0f6cbd;color:#fff;border:0;border-radius:10px;padding:11px 16px;font-weight:700;cursor:pointer;}"
      "form{margin:0;}small{color:#516173;}code{background:#eef4fb;padding:2px 6px;border-radius:6px;}"
      "</style></head><body><main>");
  html += F("<h1>AirSensor Setup</h1>");
  html += F("<small>Local setup server for the first 180 seconds after boot, or longer while Wi-Fi is unavailable.</small>");

  html += F("<div class='grid'>");
  html += "<div class='card'><strong>State</strong><br>" + escapeHtml(m_portalStatus.appState) + "</div>";
  html += "<div class='card'><strong>Wi-Fi</strong><br>";
  html += m_stationConnected ? "connected" : "not connected";
  html += "</div>";
  html += "<div class='card'><strong>Setup Window</strong><br>";
  html += String(remainingSetupSeconds);
  html += " s</div>";
  html += "<div class='card'><strong>Device UUID</strong><br>";
  html += escapeHtml(m_portalStatus.deviceUuid.length() > 0 ? m_portalStatus.deviceUuid : "-");
  html += "</div>";
  html += "<div class='card'><strong>Measurements</strong><br>";
  html += escapeHtml(m_portalStatus.measurementReady ? "ready" : "waiting");
  html += "</div>";
  html += "</div>";

  html += F("<h2>Network Status</h2><div class='grid'>");
  html += "<div class='card'><strong>Saved SSID</strong><br>" +
          escapeHtml(m_config ? (m_config->wifiSsid.length() > 0 ? m_config->wifiSsid : "-") : "-") + "</div>";
  html += "<div class='card'><strong>Station IP</strong><br>" +
          escapeHtml(m_stationConnected ? WiFi.localIP().toString() : "-") + "</div>";
  html += "<div class='card'><strong>AP SSID</strong><br>" + escapeHtml(m_accessPointSsid) + "</div>";
  html += "<div class='card'><strong>AP IP</strong><br>" +
          escapeHtml(m_accessPointActive ? WiFi.softAPIP().toString() : "-") + "</div>";
  html += "</div>";

  html += F("<h2>Sensors</h2><div class='grid'>");
  html += "<div class='card'><strong>BME280</strong><br>" +
          escapeHtml(m_portalStatus.bme280Ok ? "ready" : "not ready") + "</div>";
  html += "<div class='card'><strong>SCD30</strong><br>" +
          escapeHtml(m_portalStatus.scd30Ok ? "ready" : "not ready") + "</div>";
  html += "<div class='card'><strong>Battery</strong><br>";
  if (m_portalStatus.hasBattery && !isnan(m_portalStatus.batteryVoltage)) {
    html += escapeHtml(String(m_portalStatus.batteryVoltage, 3) + " V");
    if (m_portalStatus.batteryPercent >= 0) {
      html += escapeHtml(String(" / ") + String(m_portalStatus.batteryPercent) + "%");
    }
  } else {
    html += "-";
  }
  html += "</div>";
  html += "<div class='card'><strong>Buzzer</strong><br>" +
          escapeHtml(m_portalStatus.buzzerEnabled ? "enabled" : "disabled") + "</div>";
  html += "<div class='card'><strong>CO2 Alarm</strong><br>";
  if (m_portalStatus.co2AlarmEnabled) {
    html += escapeHtml(String(">= ") + String(m_portalStatus.co2AlarmPpm) + " ppm");
  } else {
    html += "disabled";
  }
  html += "</div>";
  html += "</div>";

  html += F("<h2>Backend</h2><div class='grid'>");
  html += "<div class='card'><strong>API Base URL</strong><br>" +
          escapeHtml(m_config ? m_config->apiBaseUrl : String()) + "</div>";
  html += "<div class='card'><strong>Backend Error</strong><br>" +
          escapeHtml(m_portalStatus.backendError.length() > 0 ? m_portalStatus.backendError : "-") + "</div>";
  html += "</div>";

  html += F("<h2>Update Wi-Fi</h2><form method='post' action='/wifi'>");
  html += F("<label for='ssid'>SSID</label><input id='ssid' name='ssid' required>");
  html += F("<label for='password'>Password</label><input id='password' name='password' type='password'>");
  html += F("<label for='api_base_url'>API Base URL</label><input id='api_base_url' name='api_base_url' value='");
  html += escapeHtml(m_config ? m_config->apiBaseUrl : String());
  html += F("'>");
  html += F("<button type='submit'>Save And Reconnect</button></form>");

  html += F("<h2>Actions</h2><form method='post' action='/reconnect'><button type='submit'>Reconnect Now</button></form>");
  html += F("<p><small>Status JSON: <code>GET /status</code></small></p>");
  html += F("</main></body></html>");
  return html;
}

String ConnectivityManager::escapeHtml(const String &value) const {
  String escaped = value;
  escaped.replace("&", "&amp;");
  escaped.replace("<", "&lt;");
  escaped.replace(">", "&gt;");
  escaped.replace("\"", "&quot;");
  escaped.replace("'", "&#39;");
  return escaped;
}
