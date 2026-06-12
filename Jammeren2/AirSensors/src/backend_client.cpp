#include "backend_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

namespace {

constexpr char kAirDeviceType[] = "AirQualityStation";
constexpr uint16_t kHttpTimeoutMs = 10000;

String joinUrl(const String &baseUrl, const String &path) {
  if (path.startsWith("/")) {
    return baseUrl + path;
  }
  return baseUrl + "/" + path;
}

}  // namespace

bool BackendClient::registerDevice(DeviceConfig &config) {
  sanitizeConfig(config);

  const String currentHash = computeHardwareHash(kAirDeviceType);
  const String claimHash = computeLegacyHardwareHash(config.wifiSsid, config.wifiPassword.length());
  DynamicJsonDocument request(512);
  request["type"] = kAirDeviceType;
  request["hash"] = currentHash;
  request["claim_hash"] = claimHash;
  request["hardware_identity"] = deviceHardwareIdentity();

  String payload;
  serializeJson(request, payload);

  String responseBody;
  if (!postJson(joinUrl(config.apiBaseUrl, "/devices/register"), nullptr, payload, responseBody)) {
    return false;
  }

  DynamicJsonDocument response(1536);
  const DeserializationError error = deserializeJson(response, responseBody);
  if (error) {
    m_lastError = String("register json: ") + error.c_str();
    return false;
  }

  JsonObjectConst data = response["data"];
  const char *uuid = data["uuid"] | "";
  if (uuid[0] == '\0') {
    m_lastError = "register: missing uuid";
    return false;
  }

  config.deviceUuid = uuid;
  config.registeredHardwareHash = currentHash;

  const char *accessToken = data["access_token"] | "";
  const uint32_t expiresIn = data["access_expires_in"] | 0;
  if (accessToken[0] != '\0') {
    config.deviceClaimed = true;
    setToken(config, accessToken, expiresIn);
  } else {
    config.deviceClaimed = false;
    clearToken(config);
  }

  return true;
}

bool BackendClient::authenticate(DeviceConfig &config) {
  sanitizeConfig(config);

  if (config.deviceUuid.isEmpty()) {
    m_lastError = "auth: empty device uuid";
    return false;
  }

  const String currentHash = computeHardwareHash(kAirDeviceType);
  const String claimHash = computeLegacyHardwareHash(config.wifiSsid, config.wifiPassword.length());

  DynamicJsonDocument request(512);
  request["device_uuid"] = config.deviceUuid;
  request["claim_hash"] = claimHash;
  if (!config.registeredHardwareHash.isEmpty()) {
    request["hardware_hash"] = config.registeredHardwareHash;
  } else if (!currentHash.isEmpty()) {
    request["hardware_hash"] = currentHash;
  }

  if (!config.registeredHardwareHash.isEmpty() && config.registeredHardwareHash != currentHash && !currentHash.isEmpty()) {
    request["next_hardware_hash"] = currentHash;
  }

  String payload;
  serializeJson(request, payload);

  String responseBody;
  if (!postJson(joinUrl(config.apiBaseUrl, "/devices/auth"), nullptr, payload, responseBody)) {
    if (m_lastStatusCode == 403) {
      config.deviceClaimed = false;
    } else if (m_lastStatusCode == 404 || m_lastStatusCode == 409 || m_lastStatusCode == 422) {
      config.deviceUuid = "";
      config.registeredHardwareHash = "";
      config.deviceClaimed = false;
      clearToken(config);
    }
    return false;
  }

  DynamicJsonDocument response(1536);
  const DeserializationError error = deserializeJson(response, responseBody);
  if (error) {
    m_lastError = String("auth json: ") + error.c_str();
    return false;
  }

  JsonObjectConst data = response["data"];
  const char *accessToken = data["access_token"] | "";
  const uint32_t expiresIn = data["access_expires_in"] | 0;
  if (accessToken[0] == '\0') {
    m_lastError = "auth: missing access token";
    return false;
  }

  config.deviceClaimed = true;
  config.registeredHardwareHash = currentHash;
  setToken(config, accessToken, expiresIn);
  return true;
}

bool BackendClient::fetchRemoteConfig(DeviceConfig &config) {
  sanitizeConfig(config);

  if (config.deviceUuid.isEmpty() || config.accessToken.isEmpty()) {
    m_lastError = "config: device not authenticated";
    return false;
  }

  const String url = joinUrl(config.apiBaseUrl, "/devices/" + config.deviceUuid + "/config");
  String responseBody;
  if (!getJson(url, &config.accessToken, responseBody)) {
    if (m_lastStatusCode == 401) {
      clearToken(config);
    }
    return false;
  }

  DynamicJsonDocument response(3072);
  const DeserializationError error = deserializeJson(response, responseBody);
  if (error) {
    m_lastError = String("config json: ") + error.c_str();
    return false;
  }

  JsonObjectConst data = response["data"];
  const char *deviceType = data["device_type"] | "";
  if (strcmp(deviceType, kAirDeviceType) != 0) {
    m_lastError = "config: unexpected device type";
    return false;
  }

  JsonObjectConst configuration = data["configuration"];
  if (configuration.isNull()) {
    m_lastError = "config: missing configuration object";
    return false;
  }

  if (configuration.containsKey("sample_interval_ms")) {
    config.sampleIntervalMs = configuration["sample_interval_ms"].as<uint32_t>();
  }
  if (configuration.containsKey("publish_interval_ms")) {
    config.publishIntervalMs = configuration["publish_interval_ms"].as<uint32_t>();
  }
  if (configuration.containsKey("status_interval_ms")) {
    config.statusIntervalMs = configuration["status_interval_ms"].as<uint32_t>();
  }
  if (configuration.containsKey("mq_enabled_mask")) {
    config.mqEnabledMask = configuration["mq_enabled_mask"].as<uint8_t>();
  }
  if (configuration.containsKey("battery_divider_ratio")) {
    config.batteryDividerRatio = configuration["battery_divider_ratio"].as<float>();
  }
  if (configuration.containsKey("battery_empty_voltage")) {
    config.batteryEmptyVoltage = configuration["battery_empty_voltage"].as<float>();
  }
  if (configuration.containsKey("battery_full_voltage")) {
    config.batteryFullVoltage = configuration["battery_full_voltage"].as<float>();
  }
  if (configuration.containsKey("buzzer_enabled")) {
    config.buzzerEnabled = configuration["buzzer_enabled"].as<bool>();
  }
  if (configuration.containsKey("alert_co2_enabled")) {
    config.co2AlarmEnabled = configuration["alert_co2_enabled"].as<bool>();
  }
  if (configuration.containsKey("alert_co2_weak")) {
    config.co2AlarmPpm = configuration["alert_co2_weak"].as<uint16_t>();
  }

  sanitizeConfig(config);
  return true;
}

bool BackendClient::publishAirData(const DeviceConfig &config, const AirSample &sample) {
  if (config.deviceUuid.isEmpty() || config.accessToken.isEmpty()) {
    m_lastError = "air/data: device not authenticated";
    return false;
  }
  if (!sample.envOk || isnan(sample.temperatureC) || isnan(sample.humidityPct) || isnan(sample.pressureHpa) ||
      sample.co2Ppm < 0) {
    m_lastError = "air/data: incomplete sample";
    return false;
  }

  DynamicJsonDocument request(1024);
  request["status"] = "ok";
  request["message"] = "sensor_data";
  request["uuid"] = config.deviceUuid;

  JsonObject data = request.createNestedObject("data");
  data["env_ok"] = sample.envOk;
  data["temp_c"] = sample.temperatureC;
  data["humidity_pct"] = sample.humidityPct;
  data["pressure_hpa"] = sample.pressureHpa;
  data["co2_ppm"] = sample.co2Ppm;
  if (sample.batteryOk) {
    data["battery_ok"] = true;
    if (!isnan(sample.batteryVoltage)) {
      data["battery_v"] = sample.batteryVoltage;
    }
    if (sample.batteryPercent >= 0) {
      data["battery_pct"] = sample.batteryPercent;
    }
  }
  data["rssi"] = sample.rssi;
  data.createNestedArray("mq");

  String payload;
  serializeJson(request, payload);

  String responseBody;
  if (!postJson(joinUrl(config.apiBaseUrl, "/devices/" + config.deviceUuid + "/air/data"), &config.accessToken, payload,
                responseBody)) {
    return false;
  }

  return true;
}

bool BackendClient::publishAirStatus(const DeviceConfig &config, const StatusSnapshot &status) {
  if (config.deviceUuid.isEmpty() || config.accessToken.isEmpty()) {
    m_lastError = "air/status: device not authenticated";
    return false;
  }

  DynamicJsonDocument request(1024);
  request["status"] = "ok";
  request["message"] = "heartbeat";
  request["uuid"] = config.deviceUuid;

  JsonObject data = request.createNestedObject("data");
  if (status.hasBattery && !isnan(status.batteryVoltage)) {
    data["vbat"] = status.batteryVoltage;
  }
  data["rssi"] = status.rssi;
  data["uptime_ms"] = status.uptimeMs;
  data["sample_interval_ms"] = status.sampleIntervalMs;
  data["publish_interval_ms"] = status.publishIntervalMs;
  data["status_interval_ms"] = status.statusIntervalMs;
  data["mq_enabled_mask"] = status.mqEnabledMask;
  data["mq_active"] = 0;
  data["env_sensor_ok"] = status.envSensorOk;
  data["bme280_ok"] = status.bme280Ok;
  data["scd30_ok"] = status.scd30Ok;
  data["measurement_ready"] = status.measurementReady;
  data["has_battery"] = status.hasBattery;
  data["buzzer_enabled"] = status.buzzerEnabled;
  if (status.hasBattery && status.batteryPercent >= 0) {
    data["battery_pct"] = status.batteryPercent;
  }

  String payload;
  serializeJson(request, payload);

  String responseBody;
  if (!postJson(joinUrl(config.apiBaseUrl, "/devices/" + config.deviceUuid + "/air/status"), &config.accessToken, payload,
                responseBody)) {
    return false;
  }

  return true;
}

int BackendClient::lastStatusCode() const {
  return m_lastStatusCode;
}

const String &BackendClient::lastError() const {
  return m_lastError;
}

bool BackendClient::postJson(const String &url, const String *bearerToken, const String &payload, String &responseBody) {
  m_lastStatusCode = 0;
  m_lastError = "";
  responseBody = "";

  if (WiFi.status() != WL_CONNECTED) {
    m_lastError = "wifi disconnected";
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);

  if (!http.begin(client, url)) {
    m_lastError = "http begin failed";
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  if (bearerToken && !bearerToken->isEmpty()) {
    http.addHeader("Authorization", String("Bearer ") + *bearerToken);
  }

  m_lastStatusCode = http.POST(payload);
  if (m_lastStatusCode > 0) {
    responseBody = http.getString();
  }
  http.end();

  if (m_lastStatusCode < 200 || m_lastStatusCode >= 300) {
    m_lastError = "http status " + String(m_lastStatusCode);
    return false;
  }

  return true;
}

bool BackendClient::getJson(const String &url, const String *bearerToken, String &responseBody) {
  m_lastStatusCode = 0;
  m_lastError = "";
  responseBody = "";

  if (WiFi.status() != WL_CONNECTED) {
    m_lastError = "wifi disconnected";
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);

  if (!http.begin(client, url)) {
    m_lastError = "http begin failed";
    return false;
  }

  if (bearerToken && !bearerToken->isEmpty()) {
    http.addHeader("Authorization", String("Bearer ") + *bearerToken);
  }

  m_lastStatusCode = http.GET();
  if (m_lastStatusCode > 0) {
    responseBody = http.getString();
  }
  http.end();

  if (m_lastStatusCode < 200 || m_lastStatusCode >= 300) {
    m_lastError = "http status " + String(m_lastStatusCode);
    return false;
  }

  return true;
}

void BackendClient::setToken(DeviceConfig &config, const String &token, uint32_t expiresInSec) {
  config.accessToken = token;
  config.accessTokenExpiresInSec = expiresInSec;
  config.accessTokenIssuedAtMs = millis();
}

void BackendClient::clearToken(DeviceConfig &config) {
  config.accessToken = "";
  config.accessTokenExpiresInSec = 0;
  config.accessTokenIssuedAtMs = 0;
}
