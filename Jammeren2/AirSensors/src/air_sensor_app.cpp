#include "air_sensor_app.h"

#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <Wire.h>
#include <WiFi.h>

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint8_t kBatterySensePin = A0;
constexpr uint8_t kBuzzerPin = D10;
constexpr uint8_t kSwitchPin = D9;
constexpr uint8_t kBmeSdaPin = D4;
constexpr uint8_t kBmeSclPin = D5;

constexpr uint32_t kRegisterRetryIntervalMs = 10000;
constexpr uint32_t kAuthRetryIntervalMs = 10000;
constexpr uint32_t kStatusLogIntervalMs = 5000;
constexpr uint32_t kAlarmCooldownMs = 5000;
constexpr uint32_t kAlarmPulseMs = 350;
constexpr uint16_t kBuzzerToneHz = 2000;
constexpr uint32_t kMinSwitchSleepMs = 2048;
constexpr uint32_t kMaxSwitchSleepMs = 30000;

constexpr float kHighTemperatureC = 30.0f;
constexpr float kHighHumidityPct = 80.0f;
constexpr uint8_t kBmePrimaryAddress = 0x76;
constexpr uint8_t kBmeSecondaryAddress = 0x77;
constexpr uint8_t kBmeChipIdRegister = 0xD0;
constexpr uint8_t kBmeChipId = 0x60;
constexpr uint8_t kBmpChipId = 0x58;
constexpr uint8_t kBatterySampleCount = 16;
constexpr uint32_t kBatteryMaxSpreadMv = 250;

}  // namespace

void AirSensorApp::setup() {
  Serial.begin(kSerialBaud);
  delay(150);
  Serial.println();
  Serial.println(F("AirSensor boot"));

  pinMode(kBuzzerPin, OUTPUT);
  digitalWrite(kBuzzerPin, LOW);
  pinMode(kSwitchPin, INPUT_PULLUP);
  pinMode(kBatterySensePin, INPUT);

  m_configStore.load(m_config);
  sanitizeConfig(m_config);

  if (shouldEnterSleepFromSwitch()) {
    enterTimedSleep("switch active at boot");
  }

  Wire.begin(kBmeSdaPin, kBmeSclPin);
  initBmeIfNeeded(millis());

  m_connectivity.begin(m_config);
  m_state = State::WifiConnect;
  stopBuzzerTone();
}

void AirSensorApp::loop() {
  const uint32_t nowMs = millis();

  if (shouldEnterSleepFromSwitch()) {
    enterTimedSleep("switch action");
  }

  handleConnectivityEvents(nowMs);
  handleWifiConnectBeep(nowMs);
  updateStateMachine(nowMs);
  updateBuzzer(nowMs);
  updatePortalStatus(nowMs);
  printStatus(nowMs);

  delay(1);
}

void AirSensorApp::updateStateMachine(uint32_t nowMs) {
  if (shouldEnterSleepFromSwitch()) {
    enterTimedSleep("switch action");
  }

  if (!m_connectivity.isStationConnected()) {
    m_state = m_connectivity.isFallbackMode() ? State::SoftApFallback : State::WifiConnect;
    return;
  }

  if (!ensureBackendSession(nowMs)) {
    m_state = State::BackendAuth;
    return;
  }

  m_state = State::NormalRun;
  refreshRemoteConfig(nowMs, m_forceConfigRefresh);
  if (shouldEnterSleepFromSwitch()) {
    enterTimedSleep("switch action after config");
  }

  sampleEnvironment(nowMs);
  applyAlarmLogic(nowMs);
  publishTelemetry(nowMs);
}

void AirSensorApp::handleConnectivityEvents(uint32_t nowMs) {
  m_connectivity.loop(nowMs);

  bool shouldPersist = false;
  if (m_connectivity.consumeConfigChanged()) {
    shouldPersist = true;
    m_forceConfigRefresh = true;
    clearAccessToken();
  }

  if (m_connectivity.consumeReconnectRequested()) {
    shouldPersist = true;
    m_forceConfigRefresh = true;
    clearAccessToken();
  }

  if (shouldPersist) {
    m_configStore.save(m_config);
  }
}

void AirSensorApp::handleWifiConnectBeep(uint32_t nowMs) {
  const bool stationConnected = m_connectivity.isStationConnected();
  if (stationConnected && !m_wasStationConnected) {
    m_forceBuzzerUntilAtMs = nowMs + kAlarmPulseMs;
    Serial.println(F("Wi-Fi connected, beep"));
  }

  m_wasStationConnected = stationConnected;
}

bool AirSensorApp::ensureBackendSession(uint32_t nowMs) {
  if (m_config.deviceUuid.isEmpty()) {
    if (nowMs - m_lastRegisterAttemptAtMs < kRegisterRetryIntervalMs) {
      return false;
    }

    m_lastRegisterAttemptAtMs = nowMs;
    if (m_backend.registerDevice(m_config)) {
      m_configStore.save(m_config);
      m_forceConfigRefresh = true;
      return m_config.deviceClaimed && hasFreshAccessToken(m_config, nowMs);
    }

    return false;
  }

  if (!hasFreshAccessToken(m_config, nowMs)) {
    if (nowMs - m_lastAuthAttemptAtMs < kAuthRetryIntervalMs) {
      return false;
    }

    m_lastAuthAttemptAtMs = nowMs;
    if (!m_backend.authenticate(m_config)) {
      if (m_backend.lastStatusCode() == 401) {
        clearAccessToken();
      }
      m_configStore.save(m_config);
      return false;
    }

    m_configStore.save(m_config);
    m_forceConfigRefresh = true;
  }

  return hasFreshAccessToken(m_config, nowMs);
}

void AirSensorApp::refreshRemoteConfig(uint32_t nowMs, bool force) {
  if (!force && nowMs - m_lastConfigRefreshAtMs < m_config.configRefreshIntervalMs) {
    return;
  }

  if (!m_backend.fetchRemoteConfig(m_config)) {
    if (m_backend.lastStatusCode() == 401) {
      clearAccessToken();
      m_configStore.save(m_config);
    }
    return;
  }

  m_lastConfigRefreshAtMs = nowMs;
  m_forceConfigRefresh = false;
  m_configStore.save(m_config);
  printConfigToSerial();
}

void AirSensorApp::sampleEnvironment(uint32_t nowMs) {
  if (nowMs - m_lastSampleAtMs < m_config.sampleIntervalMs) {
    return;
  }

  m_lastSampleAtMs = nowMs;
  m_lastSample = AirSample{};
  m_lastSample.envOk = false;
  m_lastSample.rssi = m_connectivity.rssi();

  updateBatteryTelemetry();
  m_lastSample.batteryOk = m_hasBatteryTelemetry;
  m_lastSample.batteryVoltage = m_lastBatteryVoltage;
  m_lastSample.batteryPercent = m_lastBatteryPercent;

  if (!initBmeIfNeeded(nowMs)) {
    return;
  }

  const float temperatureC = m_bme.readTemperature();
  const float humidityPct = m_bme.readHumidity();
  const float pressureHpa = m_bme.readPressure() / 100.0f;

  if (isnan(temperatureC) || isnan(humidityPct) || isnan(pressureHpa) || pressureHpa <= 0.0f) {
    m_envSensorOk = false;
    return;
  }

  m_envSensorOk = true;
  m_lastSample.envOk = true;
  m_lastSample.temperatureC = temperatureC;
  m_lastSample.humidityPct = humidityPct;
  m_lastSample.pressureHpa = pressureHpa;
}

void AirSensorApp::publishTelemetry(uint32_t nowMs) {
  if (nowMs - m_lastPublishAtMs >= m_config.publishIntervalMs) {
    if (m_backend.publishAirData(m_config, m_lastSample)) {
      m_lastPublishAtMs = nowMs;
    } else if (m_backend.lastStatusCode() == 401) {
      clearAccessToken();
      m_configStore.save(m_config);
      return;
    }
  }

  if (nowMs - m_lastStatusAtMs >= m_config.statusIntervalMs) {
    StatusSnapshot status;
    status.envSensorOk = m_envSensorOk;
    status.hasBattery = m_hasBatteryTelemetry;
    status.switchActive = isSwitchActive();
    status.batteryVoltage = m_lastBatteryVoltage;
    status.batteryPercent = m_lastBatteryPercent;
    status.rssi = m_connectivity.rssi();
    status.uptimeMs = nowMs;
    status.sampleIntervalMs = m_config.sampleIntervalMs;
    status.publishIntervalMs = m_config.publishIntervalMs;
    status.statusIntervalMs = m_config.statusIntervalMs;
    status.mqEnabledMask = m_config.mqEnabledMask;
    status.buzzerEnabled = m_config.buzzerEnabled;
    status.buzzerMuted = isBuzzerMutedBySwitch();
    status.switchAction = m_config.switchAction;

    if (m_backend.publishAirStatus(m_config, status)) {
      m_lastStatusAtMs = nowMs;
    } else if (m_backend.lastStatusCode() == 401) {
      clearAccessToken();
      m_configStore.save(m_config);
    }
  }
}

void AirSensorApp::updateBatteryTelemetry() {
  m_hasBatteryTelemetry = false;
  m_lastBatteryVoltage = NAN;
  m_lastBatteryPercent = -1;

  uint32_t sumMv = 0;
  uint32_t minMv = UINT32_MAX;
  uint32_t maxMv = 0;
  uint8_t validSamples = 0;

  for (uint8_t sample = 0; sample < kBatterySampleCount; ++sample) {
    const uint32_t measuredMv = analogReadMilliVolts(kBatterySensePin);
    if (measuredMv == 0) {
      continue;
    }

    sumMv += measuredMv;
    minMv = measuredMv < minMv ? measuredMv : minMv;
    maxMv = measuredMv > maxMv ? measuredMv : maxMv;
    ++validSamples;
  }

  if (validSamples < 4 || maxMv == 0 || (maxMv - minMv) > kBatteryMaxSpreadMv) {
    return;
  }

  const float sensedVoltage = (static_cast<float>(sumMv) / validSamples) / 1000.0f;
  const float batteryVoltage = sensedVoltage * m_config.batteryDividerRatio;
  const float minExpectedVoltage =
      m_config.batteryEmptyVoltage > 0.2f ? (m_config.batteryEmptyVoltage - 0.2f) : m_config.batteryEmptyVoltage;
  const float maxExpectedVoltage = m_config.batteryFullVoltage + 0.8f;
  if (batteryVoltage < minExpectedVoltage || batteryVoltage > maxExpectedVoltage) {
    return;
  }

  const float batterySpan = m_config.batteryFullVoltage - m_config.batteryEmptyVoltage;
  int batteryPercent = -1;
  if (batterySpan > 0.01f) {
    const float percent = ((batteryVoltage - m_config.batteryEmptyVoltage) / batterySpan) * 100.0f;
    batteryPercent = static_cast<int>(lroundf(percent));
    if (batteryPercent < 0) {
      batteryPercent = 0;
    } else if (batteryPercent > 100) {
      batteryPercent = 100;
    }
  }

  m_hasBatteryTelemetry = true;
  m_lastBatteryVoltage = batteryVoltage;
  m_lastBatteryPercent = batteryPercent;
}

void AirSensorApp::updateBuzzer(uint32_t nowMs) {
  const bool forcedBeepOn = nowMs < m_forceBuzzerUntilAtMs;
  const bool alarmBeepOn = isBuzzerOutputEnabled() && nowMs < m_buzzerUntilAtMs;
  const bool buzzerOn = forcedBeepOn || alarmBeepOn;

  if (buzzerOn == m_buzzerToneActive) {
    return;
  }

  if (buzzerOn) {
    startBuzzerTone();
  } else {
    stopBuzzerTone();
  }
}

void AirSensorApp::startBuzzerTone() {
  if (m_buzzerToneActive) {
    return;
  }

  tone(kBuzzerPin, kBuzzerToneHz);
  m_buzzerToneActive = true;
}

void AirSensorApp::stopBuzzerTone() {
  if (!m_buzzerToneActive) {
    pinMode(kBuzzerPin, OUTPUT);
    digitalWrite(kBuzzerPin, LOW);
    return;
  }

  noTone(kBuzzerPin);
  pinMode(kBuzzerPin, OUTPUT);
  digitalWrite(kBuzzerPin, LOW);
  m_buzzerToneActive = false;
}

void AirSensorApp::applyAlarmLogic(uint32_t nowMs) {
  if (!isBuzzerOutputEnabled() || !m_lastSample.envOk) {
    return;
  }

  const bool temperatureCritical = !isnan(m_lastSample.temperatureC) && m_lastSample.temperatureC >= kHighTemperatureC;
  const bool humidityCritical = !isnan(m_lastSample.humidityPct) && m_lastSample.humidityPct >= kHighHumidityPct;
  if (!temperatureCritical && !humidityCritical) {
    return;
  }

  if (nowMs - m_lastAlarmAtMs < kAlarmCooldownMs) {
    return;
  }

  m_lastAlarmAtMs = nowMs;
  m_buzzerUntilAtMs = nowMs + kAlarmPulseMs;
}

void AirSensorApp::updatePortalStatus(uint32_t nowMs) {
  PortalStatusSnapshot portalStatus;
  portalStatus.appState = stateLabel();
  portalStatus.backendError = m_backend.lastError();
  portalStatus.deviceUuid = m_config.deviceUuid;
  portalStatus.envSensorOk = m_envSensorOk;
  portalStatus.switchActive = isSwitchActive();
  portalStatus.switchAction = m_config.switchAction;
  portalStatus.accessTokenPresent = !m_config.accessToken.isEmpty();
  portalStatus.buzzerEnabled = m_config.buzzerEnabled;
  portalStatus.buzzerMuted = isBuzzerMutedBySwitch();
  portalStatus.hasBattery = m_hasBatteryTelemetry;
  portalStatus.batteryVoltage = m_lastBatteryVoltage;
  portalStatus.batteryPercent = m_lastBatteryPercent;
  portalStatus.uptimeMs = nowMs;
  m_connectivity.setPortalStatus(portalStatus);
}

void AirSensorApp::printStatus(uint32_t nowMs) {
  if (nowMs - m_lastStatusLogAtMs < kStatusLogIntervalMs) {
    return;
  }

  m_lastStatusLogAtMs = nowMs;
  Serial.printf(
      "state=%s wifi=%s ap=%s env_ok=%s switch=%s action=%s rssi=%d vbat=%.3f temp=%.2f hum=%.2f press=%.2f uuid=%s\n",
      stateLabel(),
                m_connectivity.isStationConnected() ? "up" : "down", m_connectivity.isAccessPointActive() ? "on" : "off",
                m_envSensorOk ? "yes" : "no", isSwitchActive() ? "active" : "idle", m_config.switchAction.c_str(),
                m_connectivity.rssi(), m_lastBatteryVoltage, m_lastSample.temperatureC,
                m_lastSample.humidityPct, m_lastSample.pressureHpa,
                m_config.deviceUuid.length() > 0 ? m_config.deviceUuid.c_str() : "-");
}

void AirSensorApp::printConfigToSerial() const {
  Serial.println(F("Remote config received:"));
  Serial.printf("  api_base_url=%s\n", m_config.apiBaseUrl.c_str());
  Serial.printf("  sample_interval_ms=%lu\n", static_cast<unsigned long>(m_config.sampleIntervalMs));
  Serial.printf("  publish_interval_ms=%lu\n", static_cast<unsigned long>(m_config.publishIntervalMs));
  Serial.printf("  status_interval_ms=%lu\n", static_cast<unsigned long>(m_config.statusIntervalMs));
  Serial.printf("  config_refresh_interval_ms=%lu\n", static_cast<unsigned long>(m_config.configRefreshIntervalMs));
  Serial.printf("  mq_enabled_mask=%u\n", static_cast<unsigned>(m_config.mqEnabledMask));
  Serial.printf("  battery_divider_ratio=%.3f\n", m_config.batteryDividerRatio);
  Serial.printf("  battery_empty_voltage=%.3f\n", m_config.batteryEmptyVoltage);
  Serial.printf("  battery_full_voltage=%.3f\n", m_config.batteryFullVoltage);
  Serial.printf("  buzzer_enabled=%s\n", m_config.buzzerEnabled ? "true" : "false");
  Serial.printf("  switch_action=%s\n", m_config.switchAction.c_str());
  Serial.printf("  device_uuid=%s\n", m_config.deviceUuid.length() > 0 ? m_config.deviceUuid.c_str() : "-");
}

void AirSensorApp::enterTimedSleep(const char *reason) {
  const uint64_t durationUs = sleepDurationUs();

  Serial.print(F("Entering timed sleep: "));
  Serial.println(reason ? reason : "requested");
  Serial.printf("Wake in %llu ms\n", durationUs / 1000ULL);
  Serial.flush();

  stopBuzzerTone();
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_OFF);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_timer_wakeup(durationUs);

  delay(20);
  esp_deep_sleep_start();
}

void AirSensorApp::clearAccessToken() {
  m_config.accessToken = "";
  m_config.accessTokenExpiresInSec = 0;
  m_config.accessTokenIssuedAtMs = 0;
}

bool AirSensorApp::initBmeIfNeeded(uint32_t nowMs) {
  if (m_envSensorOk) {
    return true;
  }

  if (nowMs - m_lastBmeInitAttemptAtMs < 30000 && m_lastBmeInitAttemptAtMs != 0) {
    return false;
  }

  m_lastBmeInitAttemptAtMs = nowMs;
  m_envSensorOk = m_bme.begin(kBmePrimaryAddress, &Wire) || m_bme.begin(kBmeSecondaryAddress, &Wire);
  if (m_envSensorOk) {
    Serial.println(F("BME280 ready"));
  } else {
    Serial.println(F("BME280 not detected, scanning I2C bus"));
    logI2cScan();
  }
  return m_envSensorOk;
}

void AirSensorApp::logI2cScan() {
  bool foundAnyDevice = false;
  for (uint8_t address = 1; address < 127; ++address) {
    Wire.beginTransmission(address);
    const uint8_t error = Wire.endTransmission();
    if (error != 0) {
      continue;
    }

    foundAnyDevice = true;
    Serial.printf("I2C device found at 0x%02X", address);
    const uint8_t chipId = readI2cRegister(address, kBmeChipIdRegister);
    if (chipId == kBmeChipId) {
      Serial.println(F(" chip_id=0x60 (BME280)"));
    } else if (chipId == kBmpChipId) {
      Serial.println(F(" chip_id=0x58 (BMP280, humidity unavailable)"));
    } else if (chipId != 0xFF) {
      Serial.printf(" chip_id=0x%02X\n", chipId);
    } else {
      Serial.println();
    }
  }

  if (!foundAnyDevice) {
    Serial.printf("I2C scan: no devices on SDA=%u SCL=%u\n", kBmeSdaPin, kBmeSclPin);
  }
}

uint8_t AirSensorApp::readI2cRegister(uint8_t address, uint8_t reg) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return 0xFF;
  }

  const uint8_t readCount = Wire.requestFrom(static_cast<int>(address), 1);
  if (readCount != 1 || !Wire.available()) {
    return 0xFF;
  }

  return Wire.read();
}

bool AirSensorApp::isSwitchActive() const {
  return digitalRead(kSwitchPin) == LOW;
}

bool AirSensorApp::isBuzzerMutedBySwitch() const {
  return m_config.switchAction == "mute_buzzer" && isSwitchActive();
}

bool AirSensorApp::isBuzzerOutputEnabled() const {
  return m_config.buzzerEnabled && !isBuzzerMutedBySwitch();
}

bool AirSensorApp::shouldEnterSleepFromSwitch() const {
  return m_config.switchAction == "sleep" && isSwitchActive();
}

uint64_t AirSensorApp::sleepDurationUs() const {
  uint32_t sleepMs = m_config.sampleIntervalMs;
  if (sleepMs < kMinSwitchSleepMs) {
    sleepMs = kMinSwitchSleepMs;
  } else if (sleepMs > kMaxSwitchSleepMs) {
    sleepMs = kMaxSwitchSleepMs;
  }

  return static_cast<uint64_t>(sleepMs) * 1000ULL;
}

const char *AirSensorApp::stateLabel() const {
  switch (m_state) {
    case State::Boot:
      return "boot";
    case State::WifiConnect:
      return "wifi_connect";
    case State::SoftApFallback:
      return "softap_fallback";
    case State::BackendAuth:
      return "backend_auth";
    case State::NormalRun:
      return "normal_run";
    default:
      return "unknown";
  }
}
