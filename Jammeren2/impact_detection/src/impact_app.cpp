#include "impact_app.h"

#include <ESP8266WiFi.h>

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint8_t kBatteryPin = A0;
constexpr float kBatteryScale = 5.0f / 1023.0f;

constexpr char kDeviceType[] = "ImpactDetector";
constexpr char kRegisterPath[] = "/devices/register";

constexpr uint32_t kHeartbeatIntervalMs = 5000;
constexpr uint32_t kConfigPollIntervalMs = 5000;
constexpr uint32_t kRegisterRetryIntervalMs = 5000;
constexpr uint32_t kImpactThrottleMs = 200;
constexpr uint32_t kStatusLogIntervalMs = 1000;

}  // namespace

void ImpactApp::setup() {
  Serial.begin(kSerialBaud);
  delay(100);
  Serial.println();
  Serial.println(F("Impact detector boot"));

  m_feedback.begin();
  m_configStore.load(m_config);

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
  const uint32_t payloadHash = root["hash"] | data["hash"] | 0;

  if (uuid[0] == '\0') {
    return;
  }

  if (payloadHash != 0 && payloadHash != currentRegistrationHash()) {
    return;
  }

  copyCString(m_config.uuid, uuid);
  m_configStore.save(m_config);
  pollRemoteSetup();
  publishHeartbeat();

  Serial.print(F("Device UUID assigned: "));
  Serial.println(m_config.uuid);
}

void ImpactApp::onSetupMessage(JsonObjectConst root) {
  const JsonObjectConst data = root["data"];

  const auto readBool = [&](const char *key, bool fallback) {
    if (!data.isNull() && data.containsKey(key)) {
      return data[key].as<bool>();
    }
    if (root.containsKey(key)) {
      return root[key].as<bool>();
    }
    return fallback;
  };

  const auto readUint = [&](const char *key, uint16_t fallback) {
    if (!data.isNull() && data.containsKey(key)) {
      return static_cast<uint16_t>(data[key].as<unsigned int>());
    }
    if (root.containsKey(key)) {
      return static_cast<uint16_t>(root[key].as<unsigned int>());
    }
    return fallback;
  };

  const auto readFloat = [&](const char *key, float fallback) {
    if (!data.isNull() && data.containsKey(key)) {
      return data[key].as<float>();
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

  if (!data.isNull() && data.containsKey("light")) {
    updatedConfig.lightThresholdG = data["light"].as<float>();
  }
  if (!data.isNull() && data.containsKey("strong")) {
    updatedConfig.strongThresholdG = data["strong"].as<float>();
  }
  if (!data.isNull() && data.containsKey("buzzer")) {
    updatedConfig.buzzerEnabled = data["buzzer"].as<bool>();
  }

  sanitizeConfig(updatedConfig);

  const bool frequencyChanged = updatedConfig.imuFreqHz != m_config.imuFreqHz;
  m_config = updatedConfig;
  m_configStore.save(m_config);

  if (frequencyChanged) {
    m_imu.applyRate(m_config.imuFreqHz);
  }

  publishHeartbeat();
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

  if (m_lastAccelMagnitudeG >= m_config.strongThresholdG) {
    m_feedback.triggerImpact(ImpactLevel::Strong, m_config.buzzerEnabled);
    publishImpactEvent(ImpactLevel::Strong, m_lastAccelMagnitudeG);
  } else if (m_lastAccelMagnitudeG >= m_config.lightThresholdG) {
    m_feedback.triggerImpact(ImpactLevel::Light, m_config.buzzerEnabled);
    publishImpactEvent(ImpactLevel::Light, m_lastAccelMagnitudeG);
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
#endif

  if (m_config.uuid[0] == '\0') {
    if (millis() - m_lastRegisterAtMs >= kRegisterRetryIntervalMs) {
      publishRegistration();
    }
    return;
  }

  if (millis() - m_lastHeartbeatAtMs >= kHeartbeatIntervalMs) {
    publishHeartbeat();
  }

  if (millis() - m_lastConfigPollAtMs >= kConfigPollIntervalMs) {
    pollRemoteSetup();
  }
}

void ImpactApp::publishRegistration() {
  StaticJsonDocument<384> request;
  request["status"] = "ok";
  request["message"] = "register";
  JsonObject data = request.createNestedObject("data");
  data["type"] = kDeviceType;
  data["hash"] = currentRegistrationHash();
  data["chip_id"] = ESP.getChipId();
  data["api_base_url"] = m_config.apiBaseUrl;

  StaticJsonDocument<384> response;
  if (m_connectivity.postJson(kRegisterPath, request, &response)) {
    m_lastRegisterAtMs = millis();
    const JsonObjectConst root = response.as<JsonObjectConst>();
    if (!root.isNull()) {
      onRegistrationMessage(root);
    }
  }
}

void ImpactApp::publishHeartbeat() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

  char path[kApiPathLength];
  snprintf(path, sizeof(path), "/devices/%s/impact/status", m_config.uuid);

  StaticJsonDocument<384> request;
  request["status"] = "ok";
  request["message"] = "heartbeat";
  request["uuid"] = m_config.uuid;

  JsonObject data = request.createNestedObject("data");
  data["vbat"] = readBatteryVoltage();
  data["rssi"] = m_connectivity.wifiRssi();
  data["uptime_ms"] = millis();
  data["imu_freq"] = m_config.imuFreqHz;
  data["light_threshold_g"] = m_config.lightThresholdG;
  data["strong_threshold_g"] = m_config.strongThresholdG;
  data["buzzer_enabled"] = m_config.buzzerEnabled;
  data["temp_c"] = m_lastTemperatureC;

  if (m_connectivity.postJson(path, request)) {
    m_lastHeartbeatAtMs = millis();
  }
}

void ImpactApp::publishImpactEvent(ImpactLevel level, float accelMagnitudeG) {
  if (m_config.uuid[0] == '\0') {
    return;
  }

  if (millis() - m_lastImpactPublishAtMs < kImpactThrottleMs) {
    return;
  }

  char path[kApiPathLength];
  snprintf(path, sizeof(path), "/devices/%s/impact/event", m_config.uuid);

  StaticJsonDocument<384> request;
  request["status"] = "ok";
  request["message"] = "impact";
  request["uuid"] = m_config.uuid;

  JsonObject data = request.createNestedObject("data");
  data["level"] = level == ImpactLevel::Strong ? "strong" : "light";
  data["accel"] = accelMagnitudeG;
  data["vbat"] = readBatteryVoltage();
  data["uptime_ms"] = millis();

  if (m_connectivity.postJson(path, request)) {
    m_lastImpactPublishAtMs = millis();
  }
}

void ImpactApp::pollRemoteSetup() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

  char path[kApiPathLength];
  snprintf(path, sizeof(path), "/devices/%s/config", m_config.uuid);

  StaticJsonDocument<384> response;
  if (!m_connectivity.getJson(path, response)) {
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
  const char *transportName = "https";
#endif

  Serial.printf(
      "wifi=%s link=%s accel=%.2fg temp=%.2fC vbat=%.2fV uuid=%s\n",
      m_connectivity.isWifiWaiting() ? "wait" : "up",
      m_connectivity.isApiReady() ? transportName : "down",
      m_lastAccelMagnitudeG,
      m_lastTemperatureC,
      readBatteryVoltage(),
      m_config.uuid[0] == '\0' ? "-" : m_config.uuid);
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

uint32_t ImpactApp::currentRegistrationHash() const {
#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
  const String seed = String("serial:") + String(ESP.getChipId(), HEX);
#else
  const String ssid = WiFi.SSID();
  const String passwordLength = String(WiFi.psk().length());
  const String seed = ssid + passwordLength;
#endif
  return calculateCrc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length());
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
