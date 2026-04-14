#include "air_app.h"

#include <WiFi.h>

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr char kDeviceType[] = "AirQualityStation";
constexpr char kRegisterTopic[] = "device/register";
constexpr uint32_t kRegisterRetryIntervalMs = 5000;
constexpr uint32_t kStatusLogIntervalMs = 2000;

}  // namespace

void AirApp::setup() {
  Serial.begin(kSerialBaud);
  delay(100);
  Serial.println();
  Serial.println(F("Air quality station boot"));

  m_configStore.load(m_config);
  m_station.begin();

#if defined(AIR_DEBUG_SERIAL) && AIR_DEBUG_SERIAL
  if (m_config.uuid[0] == '\0') {
    snprintf(m_config.uuid, sizeof(m_config.uuid), "air-debug-%08lX", static_cast<unsigned long>(shortDeviceId()));
    m_configStore.save(m_config);
  }
#endif

  m_connectivity.begin(m_config, *this);
}

void AirApp::loop() {
  m_station.poll(m_config.sampleIntervalMs, m_config.batteryDividerRatio, m_config.batteryEmptyVoltage,
                 m_config.batteryFullVoltage);
  m_connectivity.loop();
  handleProtocol();
  printStatus();
  delay(5);
}

void AirApp::onPortalConfigUpdated() {
  m_configStore.save(m_config);
}

void AirApp::onRegistrationMessage(JsonObjectConst root) {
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
  m_connectivity.refreshSubscriptions();
  publishStatus();

  Serial.print(F("Device UUID assigned: "));
  Serial.println(m_config.uuid);
}

void AirApp::onSetupMessage(JsonObjectConst root) {
  const JsonObjectConst data = root["data"];

  const auto readUint32 = [&](const char *key, uint32_t fallback) {
    if (!data.isNull() && data.containsKey(key)) {
      return data[key].as<uint32_t>();
    }
    if (root.containsKey(key)) {
      return root[key].as<uint32_t>();
    }
    return fallback;
  };

  const auto readUint8 = [&](const char *key, uint8_t fallback) {
    if (!data.isNull() && data.containsKey(key)) {
      return data[key].as<uint8_t>();
    }
    if (root.containsKey(key)) {
      return root[key].as<uint8_t>();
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

  AirDeviceConfig updatedConfig = m_config;
  updatedConfig.sampleIntervalMs = readUint32("sample_interval_ms", updatedConfig.sampleIntervalMs);
  updatedConfig.publishIntervalMs = readUint32("publish_interval_ms", updatedConfig.publishIntervalMs);
  updatedConfig.statusIntervalMs = readUint32("status_interval_ms", updatedConfig.statusIntervalMs);
  updatedConfig.mqEnabledMask = readUint8("mq_enabled_mask", updatedConfig.mqEnabledMask);
  updatedConfig.batteryDividerRatio = readFloat("battery_divider_ratio", updatedConfig.batteryDividerRatio);
  updatedConfig.batteryEmptyVoltage = readFloat("battery_empty_voltage", updatedConfig.batteryEmptyVoltage);
  updatedConfig.batteryFullVoltage = readFloat("battery_full_voltage", updatedConfig.batteryFullVoltage);

  sanitizeConfig(updatedConfig);
  m_config = updatedConfig;
  m_configStore.save(m_config);

  publishStatus();
  Serial.println(F("Remote setup applied"));
}

void AirApp::handleProtocol() {
  if (!m_connectivity.isMqttConnected()) {
    return;
  }

#if defined(AIR_DEBUG_SERIAL) && AIR_DEBUG_SERIAL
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

  if (millis() - m_lastDataPublishAtMs >= m_config.publishIntervalMs) {
    publishData();
  }

  if (millis() - m_lastStatusPublishAtMs >= m_config.statusIntervalMs) {
    publishStatus();
  }
}

void AirApp::publishRegistration() {
  StaticJsonDocument<768> document;
  document["status"] = "ok";
  document["message"] = "register";

  JsonObject data = document.createNestedObject("data");
  data["type"] = kDeviceType;
  data["hash"] = currentRegistrationHash();
  data["mq_max"] = kMaxMqSensors;
  data["active_mq"] = activeMqCount();
  data["has_env"] = m_station.isEnvironmentAvailable();
  data["has_battery"] = kBatteryAdcPin >= 0;

  JsonArray mqPins = data.createNestedArray("mq_channels");
  const MqReading *mqReadings = m_station.mqReadings();
  for (size_t index = 0; index < m_station.mqCount(); ++index) {
    JsonObject item = mqPins.createNestedObject();
    item["index"] = index;
    item["label"] = mqReadings[index].label;
    item["pin"] = mqReadings[index].pin;
    item["enabled"] = isMqEnabled(index);
  }

  if (m_connectivity.publishDocument(kRegisterTopic, document)) {
    m_lastRegisterAtMs = millis();
  }
}

void AirApp::publishData() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

  char topic[kTopicLength];
  snprintf(topic, sizeof(topic), "device/%s/air/data", m_config.uuid);

  StaticJsonDocument<kPayloadLength> document;
  document["status"] = "ok";
  document["message"] = "sensor_data";
  document["uuid"] = m_config.uuid;

  JsonObject data = document.createNestedObject("data");
  const EnvironmentReading &environment = m_station.environment();
  const BatteryReading &battery = m_station.battery();

  data["env_ok"] = environment.available;
  if (environment.available) {
    data["temp_c"] = environment.temperatureC;
    data["humidity_pct"] = environment.humidityPct;
    data["pressure_hpa"] = environment.pressureHpa;
  }

  data["battery_ok"] = battery.available;
  if (battery.available) {
    data["battery_v"] = battery.voltageV;
    data["battery_pct"] = battery.percent;
  }

  JsonArray mq = data.createNestedArray("mq");
  const MqReading *mqReadings = m_station.mqReadings();
  for (size_t index = 0; index < m_station.mqCount(); ++index) {
    if (!isMqEnabled(index) || !mqReadings[index].available) {
      continue;
    }

    JsonObject item = mq.createNestedObject();
    item["index"] = index;
    item["label"] = mqReadings[index].label;
    item["pin"] = mqReadings[index].pin;
    item["raw"] = mqReadings[index].raw;
    item["mv"] = mqReadings[index].milliVolts;
    item["percent"] = mqReadings[index].percent;
  }

  if (m_connectivity.publishDocument(topic, document)) {
    m_lastDataPublishAtMs = millis();
  }
}

void AirApp::publishStatus() {
  if (m_config.uuid[0] == '\0') {
    return;
  }

  char topic[kTopicLength];
  snprintf(topic, sizeof(topic), "device/%s/air/status", m_config.uuid);

  StaticJsonDocument<1024> document;
  document["status"] = "ok";
  document["message"] = "heartbeat";
  document["uuid"] = m_config.uuid;

  JsonObject data = document.createNestedObject("data");
  const BatteryReading &battery = m_station.battery();

  data["rssi"] = m_connectivity.wifiRssi();
  data["uptime_ms"] = millis();
  data["sample_interval_ms"] = m_config.sampleIntervalMs;
  data["publish_interval_ms"] = m_config.publishIntervalMs;
  data["status_interval_ms"] = m_config.statusIntervalMs;
  data["mq_enabled_mask"] = m_config.mqEnabledMask;
  data["mq_active"] = activeMqCount();
  data["env_sensor_ok"] = m_station.isEnvironmentAvailable();
  data["has_battery"] = battery.available;

  if (battery.available) {
    data["vbat"] = battery.voltageV;
    data["battery_pct"] = battery.percent;
  }

  if (m_connectivity.publishDocument(topic, document)) {
    m_lastStatusPublishAtMs = millis();
  }
}

void AirApp::printStatus() {
  if (millis() - m_lastStatusLogAtMs < kStatusLogIntervalMs) {
    return;
  }
  m_lastStatusLogAtMs = millis();

#if defined(AIR_DEBUG_SERIAL) && AIR_DEBUG_SERIAL
  const char *transportName = "serial";
#else
  const char *transportName = "mqtt";
#endif

  const EnvironmentReading &environment = m_station.environment();
  const BatteryReading &battery = m_station.battery();
  const MqReading *mqReadings = m_station.mqReadings();

  Serial.printf("wifi=%s link=%s temp=%.2fC hum=%.2f%% pres=%.2fhPa vbat=%.2fV batt=%u%% uuid=%s\n",
                m_connectivity.isWifiWaiting() ? "wait" : "up",
                m_connectivity.isMqttConnected() ? transportName : "down",
                environment.available ? environment.temperatureC : NAN,
                environment.available ? environment.humidityPct : NAN,
                environment.available ? environment.pressureHpa : NAN,
                battery.available ? battery.voltageV : NAN,
                battery.available ? battery.percent : 0,
                m_config.uuid[0] == '\0' ? "-" : m_config.uuid);

  for (size_t index = 0; index < m_station.mqCount(); ++index) {
    if (!isMqEnabled(index) || !mqReadings[index].available) {
      continue;
    }

    Serial.printf("  %s pin=%d raw=%u mv=%u pct=%u\n", mqReadings[index].label, mqReadings[index].pin, mqReadings[index].raw,
                  mqReadings[index].milliVolts, mqReadings[index].percent);
  }
}

bool AirApp::isMqEnabled(size_t index) const {
  if (index >= kMaxMqSensors) {
    return false;
  }
  return (m_config.mqEnabledMask & (1U << index)) != 0;
}

uint8_t AirApp::activeMqCount() const {
  uint8_t count = 0;
  for (size_t index = 0; index < kMaxMqSensors; ++index) {
    if (isMqEnabled(index)) {
      ++count;
    }
  }
  return count;
}

uint32_t AirApp::currentRegistrationHash() const {
#if defined(AIR_DEBUG_SERIAL) && AIR_DEBUG_SERIAL
  const String seed = String("serial:") + String(shortDeviceId(), HEX);
#else
  const String seed = WiFi.macAddress() + WiFi.SSID();
#endif
  return calculateCrc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length());
}

uint32_t AirApp::calculateCrc32(const uint8_t *data, size_t length) const {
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

uint32_t AirApp::shortDeviceId() const {
  return static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFFFULL);
}
