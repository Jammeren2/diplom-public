#include "impact_app.h"

#include <ESP8266WiFi.h>

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint8_t kBatteryPin = A0;
constexpr float kBatteryScale = 5.0f / 1023.0f;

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

}  // namespace

void ImpactApp::setup() {
  Serial.begin(kSerialBaud);
  delay(100);
  Serial.println();
  Serial.println(F("Impact detector boot"));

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
    snprintf(m_config.uuid, sizeof(m_config.uuid), "debug-%06X", ESP.getChipId());
    m_configStore.save(m_config);
  }
#endif

  m_connectivity.begin(m_config, *this);
}

void ImpactApp::loop() {
  pollImu();
  m_connectivity.loop();
  handleProtocol();
  m_feedback.setWifiWaiting(m_connectivity.isWifiWaiting());
  m_feedback.update();
  updateConnectivityStatus();
  printStatus();
  delay(1);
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
  m_config = updatedConfig;
  m_configStore.save(m_config);

  if (frequencyChanged) {
    m_imu.applyRate(m_config.imuFreqHz);
  }

  Serial.println(F("Remote setup applied"));
}

void ImpactApp::fatalErrorLoop(const __FlashStringHelper *message) {
  Serial.println(message);
  while (true) {
    const bool on = ((millis() / 250U) % 2U) == 0U;
    m_feedback.showFatalError(on);
    delay(50);
    yield();
  }
}

void ImpactApp::pollImu() {
  if (!m_imu.poll(m_config.imuFreqHz, m_lastAccelMagnitudeG, m_lastTemperatureC)) {
    return;
  }

  if (m_lastAccelMagnitudeG >= kMotionActivityThresholdG) {
    m_lastMotionAtMs = millis();
  }

  if (m_lastAccelMagnitudeG >= m_config.strongThresholdG) {
    m_feedback.triggerImpact(ImpactLevel::Strong, m_config.buzzerEnabled);
    queueImpactEvent(ImpactLevel::Strong, m_lastAccelMagnitudeG);
  } else if (m_lastAccelMagnitudeG >= m_config.lightThresholdG) {
    m_feedback.triggerImpact(ImpactLevel::Light, m_config.buzzerEnabled);
    queueImpactEvent(ImpactLevel::Light, m_lastAccelMagnitudeG);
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
  request["chip_id"] = ESP.getChipId();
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
    if (statusCode == 404 || statusCode == 409 || statusCode == 422) {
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
  if (!m_pendingImpactQueued) {
    m_pendingImpactQueued = true;
    m_pendingImpactLevel = level;
    m_pendingImpactAccelG = accelMagnitudeG;
    m_pendingImpactAtMs = millis();
    m_lastImpactSendAttemptAtMs = 0;
    return;
  }

  if (level == ImpactLevel::Strong && m_pendingImpactLevel != ImpactLevel::Strong) {
    m_pendingImpactLevel = ImpactLevel::Strong;
  }
  if (accelMagnitudeG > m_pendingImpactAccelG) {
    m_pendingImpactAccelG = accelMagnitudeG;
    m_pendingImpactAtMs = millis();
  }
}

void ImpactApp::publishPendingImpactEvent() {
  if (!m_pendingImpactQueued || shouldDeferBackgroundTraffic()) {
    return;
  }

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

  const String path = String("/devices/") + m_config.uuid + "/impact/event";

  DynamicJsonDocument request(384);
  request["status"] = "ok";
  request["message"] = "impact";
  request["uuid"] = m_config.uuid;

  JsonObject data = request.createNestedObject("data");
  data["level"] = m_pendingImpactLevel == ImpactLevel::Strong ? "strong" : "light";
  data["accel"] = m_pendingImpactAccelG;
  const float batteryVoltage = readBatteryVoltage();
  m_lastBatteryVoltage = batteryVoltage;
  data["vbat"] = batteryVoltage;
  data["uptime_ms"] = m_pendingImpactAtMs;

  if (m_connectivity.postJson(path.c_str(), request)) {
    m_lastImpactPublishAtMs = millis();
    m_pendingImpactQueued = false;
    m_pendingImpactLevel = ImpactLevel::None;
    m_pendingImpactAccelG = 0.0f;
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
  if (m_lastMotionAtMs == 0) {
    return false;
  }

  return millis() - m_lastMotionAtMs < kMotionQuietBeforeNetworkMs;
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
  uint32_t accumulator = 0;
  constexpr uint8_t kSamples = 8;

  for (uint8_t sample = 0; sample < kSamples; ++sample) {
    accumulator += analogRead(kBatteryPin);
    delay(2);
    yield();
  }

  return (static_cast<float>(accumulator) / kSamples) * kBatteryScale;
}

String ImpactApp::hardwareIdentity() const {
  char buffer[7];
  snprintf(buffer, sizeof(buffer), "%06X", static_cast<unsigned int>(ESP.getChipId()));
  return String("esp8266:") + buffer;
}

String ImpactApp::currentRegistrationHash() const {
  const String identity = hardwareIdentity();
  const int separatorIndex = identity.indexOf(':');
  const String stableId = separatorIndex >= 0 ? identity.substring(separatorIndex + 1) : identity;
  return String("v2:") + kDeviceType + ":" + stableId;
}

String ImpactApp::legacyRegistrationHash() const {
#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
  const String seed = String("serial:") + String(ESP.getChipId(), HEX);
#else
  const String ssid = WiFi.SSID();
  const String passwordLength = String(WiFi.psk().length());
  const String seed = ssid + passwordLength;
#endif
  return String(calculateCrc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length()));
}

void ImpactApp::updateConnectivityStatus() {
  ImpactStatusSnapshot status;
  status.accelG = m_lastAccelMagnitudeG;
  status.temperatureC = m_lastTemperatureC;
  status.batteryVoltage = m_lastBatteryVoltage;
  status.rssi = m_connectivity.wifiRssi();
  status.uptimeMs = millis();
  status.buzzerEnabled = m_config.buzzerEnabled;
  status.lightThresholdG = m_config.lightThresholdG;
  status.strongThresholdG = m_config.strongThresholdG;
  status.imuFreqHz = m_config.imuFreqHz;
  m_connectivity.setStatus(status);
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
