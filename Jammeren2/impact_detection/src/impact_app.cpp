#include "impact_app.h"

#include <WiFi.h>
#include <esp_system.h>

#include "board_pins.h"

namespace {

constexpr uint32_t kSerialBaud = 115200;

// Battery sense on GPIO1 (ADC1_CH1): a 100k/100k resistor divider halves VBAT, so the
// pin voltage is multiplied back by 2. analogReadMilliVolts() is factory-calibrated on
// the ESP32-C3, so only the divider ratio has to be undone here.
constexpr float kBatteryDividerRatio = 2.0f;

constexpr char kDeviceType[] = "ImpactDetector";
constexpr char kRegisterPath[] = "/devices/register";
constexpr char kAuthPath[] = "/devices/auth";

constexpr uint32_t kHeartbeatIntervalMs = 30000;
constexpr uint32_t kConfigPollIntervalMs = 60000;
constexpr uint32_t kRegisterRetryIntervalMs = 5000;
constexpr uint32_t kAuthRetryIntervalMs = 5000;
constexpr uint32_t kTokenExpiryGuardMs = 60000;
constexpr uint32_t kImpactThrottleMs = 200;
constexpr uint32_t kImpactRetryIntervalMs = 5000;
constexpr uint32_t kStatusLogIntervalMs = 1000;
constexpr uint32_t kMotionQuietBeforeNetworkMs = 1500;
constexpr float kMotionActivityThresholdG = 0.20f;
constexpr uint32_t kInitialConfigDelayMs = 10000;

// If the network task makes no progress for this long it is considered hung (e.g.
// blocked in a TLS handshake that never returns) and the real-time task reboots the
// chip. A single bounded request is well under this, so it only fires on a true stall.
constexpr uint32_t kNetworkStuckRebootMs = 30000;

// FreeRTOS task configuration. The real-time task sits above the network task so it
// preempts it the instant a sample is due or the LED/buzzer needs a refresh.
// ESP-IDF's xTaskCreate takes the stack depth in bytes (not words). mbedTLS runs on
// the caller's stack during the HTTPS handshake, so the network task needs a generous
// allocation.
constexpr uint32_t kRealtimeStackBytes = 4096;
constexpr uint32_t kNetworkStackBytes = 12288;
constexpr UBaseType_t kRealtimePriority = 3;
constexpr UBaseType_t kNetworkPriority = 2;
constexpr TickType_t kRealtimePeriodTicks = 1;  // ~1 ms -> smooth feedback up to >400 Hz
constexpr TickType_t kNetworkPeriodTicks = 5;

}  // namespace

void ImpactApp::setup() {
  Serial.begin(kSerialBaud);
  // Native USB CDC enumerates a moment after boot; give the host a short window so
  // the boot banner is not lost, but never block forever if no host is attached.
  const uint32_t serialDeadlineMs = millis() + 2000;
  while (!Serial && millis() < serialDeadlineMs) {
    delay(10);
  }
  delay(200);
  Serial.println();
  Serial.println(F("Impact detector boot (ESP32-C3)"));

  m_stateMutex = xSemaphoreCreateMutex();

  m_feedback.begin();
  m_configStore.load(m_config);

#if !defined(IMPACT_DEBUG_SERIAL) || !IMPACT_DEBUG_SERIAL
  if (strncmp(m_config.uuid, "debug-", 6) == 0) {
    m_config.uuid[0] = '\0';
    m_config.registeredHardwareHash[0] = '\0';
    m_configStore.save(m_config);
  }
#endif

  if (!m_imu.begin(m_config.imuFreqHz)) {
    fatalErrorLoop(F("ICM45686 initialization failed"));
  }

  if (!m_imu.calibrate(m_config.imuFreqHz, m_feedback)) {
    fatalErrorLoop(F("IMU calibration failed"));
  }

#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
  if (m_config.uuid[0] == '\0') {
    snprintf(m_config.uuid, sizeof(m_config.uuid), "debug-%06X", chipId());
    m_configStore.save(m_config);
  }
#endif

  // Seed the real-time snapshot before the tasks start so the first iteration uses
  // the persisted thresholds rather than the struct defaults.
  syncRealtimeConfig();

  // ~1 s after boot, list the visible networks so connection problems (wrong SSID,
  // 5 GHz-only AP, WPA3, weak RSSI) are obvious from the serial log.
  delay(1000);
  scanWifiNetworks();

  m_connectivity.begin(m_config, *this);

  xTaskCreate(ImpactApp::realtimeTaskTrampoline, "impact_rt", kRealtimeStackBytes, this, kRealtimePriority,
              &m_realtimeTaskHandle);
  xTaskCreate(ImpactApp::networkTaskTrampoline, "impact_net", kNetworkStackBytes, this, kNetworkPriority,
              &m_networkTaskHandle);
}

void ImpactApp::loop() {
  // All work happens in the two FreeRTOS tasks; the Arduino loop task just idles.
  vTaskDelay(pdMS_TO_TICKS(1000));
}

void ImpactApp::realtimeTaskTrampoline(void *arg) {
  static_cast<ImpactApp *>(arg)->realtimeTask();
}

void ImpactApp::networkTaskTrampoline(void *arg) {
  static_cast<ImpactApp *>(arg)->networkTask();
}

void ImpactApp::realtimeTask() {
  TickType_t lastWakeMs = xTaskGetTickCount();
  for (;;) {
    realtimeStep();
    vTaskDelayUntil(&lastWakeMs, kRealtimePeriodTicks);
  }
}

void ImpactApp::networkTask() {
  for (;;) {
    networkStep();
    vTaskDelay(kNetworkPeriodTicks);
  }
}

void ImpactApp::realtimeStep() {
  syncRealtimeConfig();
  pollImu();
  m_feedback.setWifiWaiting(m_wifiWaiting);
  m_feedback.update();

  // Software watchdog: if the network task has not advanced for too long it is wedged
  // in a network call that never returns. The real-time task is never blocked on the
  // network, so it can cleanly reboot the chip (esp_restart, no panic print -> no
  // USB-JTAG hang) and let the device try again.
  const uint32_t lastProgress = m_lastNetworkProgressMs;
  if (lastProgress != 0 && millis() - lastProgress > kNetworkStuckRebootMs) {
    Serial.println(F("Network task stuck; rebooting"));
    Serial.flush();
    esp_restart();
  }
}

void ImpactApp::networkStep() {
  m_lastNetworkProgressMs = millis();
  m_connectivity.loop();
  m_wifiWaiting = m_connectivity.isWifiWaiting();
  if (!m_backendResolveLogged && m_connectivity.isApiReady()) {
    m_backendResolveLogged = true;
    logBackendResolution();
  }
  handleProtocol();
  printStatus();
}

void ImpactApp::logBackendResolution() {
  // Resolve the backend host once and print the IP. On a network that hijacks DNS or
  // runs a transparent proxy (common on mobile uplinks), this prints an unexpected
  // address (or a private one), which explains a stalled TLS handshake to the server.
  String host = m_config.apiBaseUrl;
  const int schemeEnd = host.indexOf("://");
  if (schemeEnd >= 0) {
    host = host.substring(schemeEnd + 3);
  }
  const int slash = host.indexOf('/');
  if (slash >= 0) {
    host = host.substring(0, slash);
  }
  const int colon = host.indexOf(':');
  if (colon >= 0) {
    host = host.substring(0, colon);
  }

  IPAddress ip;
  if (WiFi.hostByName(host.c_str(), ip)) {
    Serial.printf("Backend %s resolves to %s\n", host.c_str(), ip.toString().c_str());
  } else {
    Serial.printf("Backend %s DNS resolve FAILED\n", host.c_str());
  }
}

void ImpactApp::syncRealtimeConfig() {
  xSemaphoreTake(m_stateMutex, portMAX_DELAY);
  m_rt.imuFreqHz = m_config.imuFreqHz;
  m_rt.lightThresholdG = m_config.lightThresholdG;
  m_rt.strongThresholdG = m_config.strongThresholdG;
  m_rt.buzzerEnabled = m_config.buzzerEnabled;
  const bool applyFreq = m_freqDirty;
  m_freqDirty = false;
  xSemaphoreGive(m_stateMutex);

  if (applyFreq) {
    m_imu.applyRate(m_rt.imuFreqHz);
  }
}

void ImpactApp::onPortalConfigUpdated() {
  m_configStore.save(m_config);
}

void ImpactApp::onRegistrationMessage(JsonObjectConst root) {
  if (m_config.uuid[0] != '\0') {
    return;
  }

  const JsonObjectConst data = root["data"];
  const char *uuid = root["uuid"] | data["uuid"] | "";
  const char *accessToken = root["access_token"] | data["access_token"] | "";
  const uint32_t accessExpiresIn = root["access_expires_in"] | data["access_expires_in"] | 0;

  if (uuid[0] == '\0') {
    return;
  }

  copyCString(m_config.uuid, uuid);
  copyCString(m_config.registeredHardwareHash, currentRegistrationHash().c_str());
  m_configStore.save(m_config);

  if (accessToken[0] != '\0') {
    setAccessToken(accessToken, accessExpiresIn);
    scheduleBackgroundAfterAuth();
  }

  Serial.print(F("Device UUID assigned: "));
  Serial.println(m_config.uuid);
}

void ImpactApp::onSetupMessage(JsonObjectConst root) {
  const JsonObjectConst data = root["data"];
  JsonObjectConst configData;
  if (!data.isNull() && data["configuration"].is<JsonObjectConst>()) {
    configData = data["configuration"].as<JsonObjectConst>();
  } else if (!data.isNull()) {
    configData = data;
  } else {
    configData = root;
  }

  const auto readBool = [&](const char *key, bool fallback) {
    if (!configData.isNull() && configData.containsKey(key)) {
      return configData[key].as<bool>();
    }
    if (root.containsKey(key)) {
      return root[key].as<bool>();
    }
    return fallback;
  };

  const auto readUint = [&](const char *key, uint16_t fallback) {
    if (!configData.isNull() && configData.containsKey(key)) {
      return static_cast<uint16_t>(configData[key].as<unsigned int>());
    }
    if (root.containsKey(key)) {
      return static_cast<uint16_t>(root[key].as<unsigned int>());
    }
    return fallback;
  };

  const auto readFloat = [&](const char *key, float fallback) {
    if (!configData.isNull() && configData.containsKey(key)) {
      return configData[key].as<float>();
    }
    if (root.containsKey(key)) {
      return root[key].as<float>();
    }
    return fallback;
  };

  DeviceConfig updatedConfig = m_config;
  updatedConfig.lightThresholdG = readFloat("light_threshold_g", updatedConfig.lightThresholdG);
  updatedConfig.strongThresholdG = readFloat("strong_threshold_g", updatedConfig.strongThresholdG);
  updatedConfig.imuFreqHz = readUint("imu_freq", updatedConfig.imuFreqHz);
  updatedConfig.buzzerEnabled = readBool("buzzer_enabled", updatedConfig.buzzerEnabled);

  if (!configData.isNull() && configData.containsKey("light")) {
    updatedConfig.lightThresholdG = configData["light"].as<float>();
  }
  if (!configData.isNull() && configData.containsKey("strong")) {
    updatedConfig.strongThresholdG = configData["strong"].as<float>();
  }
  if (!configData.isNull() && configData.containsKey("buzzer")) {
    updatedConfig.buzzerEnabled = configData["buzzer"].as<bool>();
  }

  sanitizeConfig(updatedConfig);

  const bool frequencyChanged = updatedConfig.imuFreqHz != m_config.imuFreqHz;

  // Publish the new config to the real-time task atomically. The IMU itself lives on
  // the real-time task, so we only flag the rate change here and let that task call
  // applyRate() during its next syncRealtimeConfig().
  xSemaphoreTake(m_stateMutex, portMAX_DELAY);
  m_config = updatedConfig;
  if (frequencyChanged) {
    m_freqDirty = true;
  }
  xSemaphoreGive(m_stateMutex);

  m_configStore.save(m_config);

  Serial.println(F("Remote setup applied"));
}

void ImpactApp::fatalErrorLoop(const __FlashStringHelper *message) {
  Serial.println(message);
  while (true) {
    const bool on = ((millis() / 250U) % 2U) == 0U;
    m_feedback.showFatalError(on);
    delay(50);
  }
}

namespace {

const char *wifiAuthName(wifi_auth_mode_t mode) {
  switch (mode) {
    case WIFI_AUTH_OPEN:
      return "OPEN";
    case WIFI_AUTH_WEP:
      return "WEP";
    case WIFI_AUTH_WPA_PSK:
      return "WPA";
    case WIFI_AUTH_WPA2_PSK:
      return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:
      return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE:
      return "WPA2-ENT";
    case WIFI_AUTH_WPA3_PSK:
      return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:
      return "WPA2/WPA3";
    default:
      return "?";
  }
}

}  // namespace

void ImpactApp::scanWifiNetworks() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false);
  Serial.print(F("Station MAC: "));
  Serial.println(WiFi.macAddress());
  Serial.println(F("Scanning Wi-Fi networks (2.4 GHz)..."));

  const int found = WiFi.scanNetworks();
  if (found <= 0) {
    Serial.println(F("  no networks found"));
  } else {
    for (int i = 0; i < found; ++i) {
      Serial.printf("  %2d: %-28s RSSI=%4d dBm  ch=%2d  %s\n", i + 1, WiFi.SSID(i).c_str(), WiFi.RSSI(i),
                    WiFi.channel(i), wifiAuthName(WiFi.encryptionType(i)));
    }
  }
  WiFi.scanDelete();
}

void ImpactApp::pollImu() {
  float accelMagnitudeG = 0.0f;
  float temperatureC = 0.0f;
  if (!m_imu.poll(m_rt.imuFreqHz, accelMagnitudeG, temperatureC)) {
    return;
  }

  m_lastAccelMagnitudeG = accelMagnitudeG;
  m_lastTemperatureC = temperatureC;

  if (accelMagnitudeG >= kMotionActivityThresholdG) {
    m_lastMotionAtMs = millis();
  }

  if (accelMagnitudeG >= m_rt.strongThresholdG) {
    m_feedback.triggerImpact(ImpactLevel::Strong, m_rt.buzzerEnabled);
    queueImpactEvent(ImpactLevel::Strong, accelMagnitudeG);
  } else if (accelMagnitudeG >= m_rt.lightThresholdG) {
    m_feedback.triggerImpact(ImpactLevel::Light, m_rt.buzzerEnabled);
    queueImpactEvent(ImpactLevel::Light, accelMagnitudeG);
  }
}

void ImpactApp::handleProtocol() {
  if (!m_connectivity.isApiReady()) {
    return;
  }

#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
  if (!m_debugRegistrationPublished) {
    publishRegistration();
    m_debugRegistrationPublished = true;
  }
#else
  if (m_config.uuid[0] == '\0') {
    if (shouldDeferBackgroundTraffic()) {
      return;
    }
    if (millis() - m_lastRegisterAtMs >= kRegisterRetryIntervalMs) {
      publishRegistration();
    }
    return;
  }

  if (!hasFreshAccessToken()) {
    if (shouldDeferBackgroundTraffic()) {
      return;
    }
    if (millis() - m_lastAuthAtMs >= kAuthRetryIntervalMs) {
      authenticateDevice();
    }
    return;
  }
#endif

  if (m_pendingImpactQueued) {
    publishPendingImpactEvent();
    return;
  }

  if (shouldDeferBackgroundTraffic()) {
    return;
  }

  if (millis() - m_lastHeartbeatAtMs >= kHeartbeatIntervalMs) {
    publishHeartbeat();
    return;
  }

  if (millis() - m_lastConfigPollAtMs >= kConfigPollIntervalMs) {
    pollRemoteSetup();
  }
}

void ImpactApp::publishRegistration() {
  m_lastRegisterAtMs = millis();

  DynamicJsonDocument request(384);
  request["type"] = kDeviceType;
  request["hash"] = currentRegistrationHash();
  request["claim_hash"] = legacyRegistrationHash();
  request["chip_id"] = chipId();
  request["hardware_identity"] = hardwareIdentity();
  request["api_base_url"] = m_config.apiBaseUrl;

  DynamicJsonDocument response(1536);
  if (m_connectivity.postJson(kRegisterPath, request, &response)) {
    const JsonObjectConst root = response.as<JsonObjectConst>();
    if (!root.isNull()) {
      onRegistrationMessage(root);
    }
  }
}

void ImpactApp::authenticateDevice() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

  clearAccessToken();

  const String currentHash = currentRegistrationHash();
  const String knownHash =
      m_config.registeredHardwareHash[0] != '\0' ? String(m_config.registeredHardwareHash) : legacyRegistrationHash();

  DynamicJsonDocument request(384);
  request["device_uuid"] = m_config.uuid;
  request["hardware_hash"] = knownHash;
  request["claim_hash"] = legacyRegistrationHash();
  if (knownHash != currentHash) {
    request["next_hardware_hash"] = currentHash;
  }

  DynamicJsonDocument response(1536);
  m_lastAuthAtMs = millis();
  if (!m_connectivity.postJson(kAuthPath, request, &response)) {
    const int statusCode = m_connectivity.lastStatusCode();
    // Drop the stored identity to force re-registration only for a self-registered
    // device. The pre-provisioned default UUID is kept so the device keeps retrying
    // auth with it instead of registering a new one.
    const bool isProvisionedDefault = strcmp(m_config.uuid, kDefaultUuid) == 0;
    if ((statusCode == 404 || statusCode == 409 || statusCode == 422) && !isProvisionedDefault) {
      m_config.uuid[0] = '\0';
      m_config.registeredHardwareHash[0] = '\0';
      m_configStore.save(m_config);
    }
    return;
  }

  const JsonObjectConst root = response.as<JsonObjectConst>();
  const JsonObjectConst data = root["data"];
  const char *uuid = root["device_uuid"] | data["device_uuid"] | m_config.uuid;
  const char *accessToken = root["access_token"] | data["access_token"] | "";
  const uint32_t accessExpiresIn = root["access_expires_in"] | data["access_expires_in"] | 0;

  if (uuid[0] == '\0' || strcmp(uuid, m_config.uuid) != 0 || accessToken[0] == '\0') {
    return;
  }

  setAccessToken(accessToken, accessExpiresIn);
  copyCString(m_config.registeredHardwareHash, currentHash.c_str());
  m_configStore.save(m_config);
  scheduleBackgroundAfterAuth();
  Serial.println(F("Device authenticated"));
}

void ImpactApp::publishHeartbeat() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

#if !defined(IMPACT_DEBUG_SERIAL) || !IMPACT_DEBUG_SERIAL
  if (!hasFreshAccessToken()) {
    return;
  }
#endif

  const String path = String("/devices/") + m_config.uuid + "/impact/status";

  DynamicJsonDocument request(384);
  request["status"] = "ok";
  request["message"] = "heartbeat";
  request["uuid"] = m_config.uuid;

  JsonObject data = request.createNestedObject("data");
  const float batteryVoltage = readBatteryVoltage();
  m_lastBatteryVoltage = batteryVoltage;
  data["vbat"] = batteryVoltage;
  data["rssi"] = m_connectivity.wifiRssi();
  data["uptime_ms"] = millis();
  data["imu_freq"] = m_config.imuFreqHz;
  data["light_threshold_g"] = m_config.lightThresholdG;
  data["strong_threshold_g"] = m_config.strongThresholdG;
  data["buzzer_enabled"] = m_config.buzzerEnabled;
  data["temp_c"] = m_lastTemperatureC;

  if (m_connectivity.postJson(path.c_str(), request)) {
    m_lastHeartbeatAtMs = millis();
  } else if (m_connectivity.lastStatusCode() == 401) {
    clearAccessToken();
  }
}

void ImpactApp::queueImpactEvent(ImpactLevel level, float accelMagnitudeG) {
  xSemaphoreTake(m_stateMutex, portMAX_DELAY);
  if (!m_pendingImpactQueued) {
    m_pendingImpactQueued = true;
    m_pendingImpactLevel = level;
    m_pendingImpactAccelG = accelMagnitudeG;
    m_pendingImpactAtMs = millis();
    ++m_pendingSeq;
  } else {
    if (level == ImpactLevel::Strong && m_pendingImpactLevel != ImpactLevel::Strong) {
      m_pendingImpactLevel = ImpactLevel::Strong;
      ++m_pendingSeq;
    }
    if (accelMagnitudeG > m_pendingImpactAccelG) {
      m_pendingImpactAccelG = accelMagnitudeG;
      m_pendingImpactAtMs = millis();
      ++m_pendingSeq;
    }
  }
  xSemaphoreGive(m_stateMutex);
}

void ImpactApp::publishPendingImpactEvent() {
  // An impact *is* motion, so shouldDeferBackgroundTraffic() must not gate it here:
  // the deferral applies only to heartbeat / config-poll background traffic. The
  // kImpactThrottleMs debounce below is the only rate limit for impact events.
  if (m_config.uuid[0] == '\0') {
    return;
  }

#if !defined(IMPACT_DEBUG_SERIAL) || !IMPACT_DEBUG_SERIAL
  if (!hasFreshAccessToken()) {
    return;
  }
#endif

  if (millis() - m_lastImpactPublishAtMs < kImpactThrottleMs) {
    return;
  }
  if (m_lastImpactSendAttemptAtMs != 0 && millis() - m_lastImpactSendAttemptAtMs < kImpactRetryIntervalMs) {
    return;
  }
  m_lastImpactSendAttemptAtMs = millis();

  // Snapshot the pending impact under the mutex without clearing it: the real-time
  // task may coalesce a stronger hit into it while we are blocked in the POST below.
  // We only clear after a successful upload, and only if no newer impact arrived.
  ImpactLevel level;
  float accelG;
  uint32_t atMs;
  uint32_t seq;
  xSemaphoreTake(m_stateMutex, portMAX_DELAY);
  if (!m_pendingImpactQueued) {
    xSemaphoreGive(m_stateMutex);
    return;
  }
  level = m_pendingImpactLevel;
  accelG = m_pendingImpactAccelG;
  atMs = m_pendingImpactAtMs;
  seq = m_pendingSeq;
  xSemaphoreGive(m_stateMutex);

  const String path = String("/devices/") + m_config.uuid + "/impact/event";

  DynamicJsonDocument request(384);
  request["status"] = "ok";
  request["message"] = "impact";
  request["uuid"] = m_config.uuid;

  JsonObject data = request.createNestedObject("data");
  data["level"] = level == ImpactLevel::Strong ? "strong" : "light";
  data["accel"] = accelG;
  const float batteryVoltage = readBatteryVoltage();
  m_lastBatteryVoltage = batteryVoltage;
  data["vbat"] = batteryVoltage;
  data["uptime_ms"] = atMs;

  if (m_connectivity.postJson(path.c_str(), request)) {
    m_lastImpactPublishAtMs = millis();
    xSemaphoreTake(m_stateMutex, portMAX_DELAY);
    // Clear only if the real-time task did not coalesce a newer/stronger impact while
    // the upload was in flight; otherwise leave it queued for the next send.
    if (m_pendingImpactQueued && m_pendingSeq == seq) {
      m_pendingImpactQueued = false;
      m_pendingImpactLevel = ImpactLevel::None;
      m_pendingImpactAccelG = 0.0f;
    }
    xSemaphoreGive(m_stateMutex);
  } else if (m_connectivity.lastStatusCode() == 401) {
    clearAccessToken();
  }
}

void ImpactApp::pollRemoteSetup() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

#if !defined(IMPACT_DEBUG_SERIAL) || !IMPACT_DEBUG_SERIAL
  if (!hasFreshAccessToken()) {
    return;
  }
#endif

  const String path = String("/devices/") + m_config.uuid + "/config";

  DynamicJsonDocument response(1536);
  if (!m_connectivity.getJson(path.c_str(), response)) {
    if (m_connectivity.lastStatusCode() == 401) {
      clearAccessToken();
    }
    return;
  }

  m_lastConfigPollAtMs = millis();
  const JsonObjectConst root = response.as<JsonObjectConst>();
  if (!root.isNull()) {
    onSetupMessage(root);
  }
}

void ImpactApp::printStatus() {
  if (millis() - m_lastStatusLogAtMs < kStatusLogIntervalMs) {
    return;
  }
  m_lastStatusLogAtMs = millis();

  // Refresh the battery reading every status line so vbat reflects the live divider
  // voltage, not just the value from the last (30 s) heartbeat.
  m_lastBatteryVoltage = readBatteryVoltage();

#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
  const char *transportName = "serial";
#else
  const char *transportName = "backend";
#endif

  Serial.printf(
      "wifi=%s link=%s accel=%.2fg temp=%.2fC vbat=%.2fV uuid=%s\n",
      m_connectivity.isWifiWaiting() ? "wait" : "up",
      m_connectivity.isApiReady() ? transportName : "down",
      m_lastAccelMagnitudeG,
      m_lastTemperatureC,
      m_lastBatteryVoltage,
      m_config.uuid[0] == '\0' ? "-" : m_config.uuid);
}

bool ImpactApp::hasFreshAccessToken() const {
  if (m_config.accessToken[0] == '\0') {
    return false;
  }

  if (m_accessTokenExpiresAtMs == 0) {
    return true;
  }

  return static_cast<int32_t>(m_accessTokenExpiresAtMs - millis()) > 0;
}

bool ImpactApp::shouldDeferBackgroundTraffic() const {
  const uint32_t lastMotionAtMs = m_lastMotionAtMs;
  if (lastMotionAtMs == 0) {
    return false;
  }

  return millis() - lastMotionAtMs < kMotionQuietBeforeNetworkMs;
}

void ImpactApp::scheduleBackgroundAfterAuth() {
  const uint32_t nowMs = millis();
  m_lastHeartbeatAtMs = nowMs;
  m_lastConfigPollAtMs =
      nowMs - (kConfigPollIntervalMs > kInitialConfigDelayMs ? kConfigPollIntervalMs - kInitialConfigDelayMs : 0);
}

void ImpactApp::setAccessToken(const char *token, uint32_t expiresInSec) {
  copyCString(m_config.accessToken, token);
  if (expiresInSec == 0) {
    m_accessTokenExpiresAtMs = 0;
    return;
  }

  uint32_t lifetimeMs = expiresInSec * 1000UL;
  const uint32_t guardMs = min(kTokenExpiryGuardMs, lifetimeMs / 4U);
  if (lifetimeMs > guardMs) {
    lifetimeMs -= guardMs;
  }
  m_accessTokenExpiresAtMs = millis() + lifetimeMs;
}

void ImpactApp::clearAccessToken() {
  m_config.accessToken[0] = '\0';
  m_accessTokenExpiresAtMs = 0;
}

float ImpactApp::readBatteryVoltage() const {
  uint32_t millivoltAccumulator = 0;
  constexpr uint8_t kSamples = 8;

  for (uint8_t sample = 0; sample < kSamples; ++sample) {
    millivoltAccumulator += analogReadMilliVolts(kPinBattery);
    delay(2);
  }

  const float pinMillivolts = static_cast<float>(millivoltAccumulator) / kSamples;
  return (pinMillivolts / 1000.0f) * kBatteryDividerRatio;
}

uint32_t ImpactApp::chipId() {
  return static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFULL);
}

String ImpactApp::hardwareIdentity() const {
  char buffer[7];
  snprintf(buffer, sizeof(buffer), "%06X", static_cast<unsigned int>(chipId()));
  return String("esp32c3:") + buffer;
}

String ImpactApp::currentRegistrationHash() const {
  // This device authenticates with a pre-provisioned identity, so its hardware hash is
  // fixed to the value stored on the backend. Returning it here (instead of deriving a
  // per-board hash from the chip id) keeps knownHash == currentHash in authenticate(),
  // so no next_hardware_hash migration is sent and the server hash is never rebound.
  return String(kDeviceHardwareHash);
}

String ImpactApp::legacyRegistrationHash() const {
#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
  const String seed = String("serial:") + String(chipId(), HEX);
#else
  const String ssid = WiFi.SSID();
  const String passwordLength = String(WiFi.psk().length());
  const String seed = ssid + passwordLength;
#endif
  return String(calculateCrc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length()));
}

uint32_t ImpactApp::calculateCrc32(const uint8_t *data, size_t length) const {
  uint32_t crc = 0xFFFFFFFFUL;

  for (size_t index = 0; index < length; ++index) {
    crc ^= data[index];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      const uint32_t mask = -(crc & 1U);
      crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
    }
  }

  return ~crc;
}
