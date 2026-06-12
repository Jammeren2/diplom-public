#include "air_sensor_app.h"

#include <Wire.h>
#include <WiFi.h>

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint8_t kBatterySensePin = A0;
constexpr uint8_t kBuzzerPin = D10;
constexpr uint8_t kBmeSdaPin = D4;
constexpr uint8_t kBmeSclPin = D5;

constexpr uint32_t kRegisterRetryIntervalMs = 10000;
constexpr uint32_t kAuthRetryIntervalMs = 10000;
constexpr uint32_t kStatusLogIntervalMs = 5000;
constexpr uint32_t kAlarmPulseMs = 350;
constexpr uint16_t kBuzzerToneHz = 2000;
constexpr uint32_t kSensorInitRetryMs = 30000;

// CO2 alarm pattern "пи пи пи — пи — пи — пи — пи пи пи": durations in ms,
// alternating beep/pause, starting with a beep (even index = beep).
constexpr uint16_t kCo2AlarmPattern[] = {
    150, 150, 150, 150, 150, 450,  // пи пи пи
    150, 450, 150, 450, 150, 450,  // пи — пи — пи —
    150, 150, 150, 150, 150,       // пи пи пи
};
constexpr size_t kCo2AlarmPatternLength = sizeof(kCo2AlarmPattern) / sizeof(kCo2AlarmPattern[0]);
// While CO2 stays above the threshold the pattern is repeated at this interval.
constexpr uint32_t kCo2AlarmRepeatMs = 30000;
constexpr uint8_t kBmePrimaryAddress = 0x76;
constexpr uint8_t kBmeSecondaryAddress = 0x77;
constexpr uint8_t kScd30Address = 0x61;
constexpr uint8_t kBmeChipIdRegister = 0xD0;
constexpr uint8_t kBmeChipId = 0x60;
constexpr uint8_t kBmpChipId = 0x58;
constexpr uint8_t kBatterySampleCount = 16;
constexpr uint32_t kBatteryMaxSpreadMv = 250;
constexpr bool kBatteryDebugEnabled = true;

uint16_t sampleIntervalSeconds(uint32_t sampleIntervalMs) {
  uint32_t intervalSec = (sampleIntervalMs + 999U) / 1000U;
  if (intervalSec < 2U) {
    intervalSec = 2U;
  } else if (intervalSec > 1800U) {
    intervalSec = 1800U;
  }
  return static_cast<uint16_t>(intervalSec);
}

}  // namespace

void AirSensorApp::setup() {
  Serial.begin(kSerialBaud);
  delay(150);
  Serial.println();
  Serial.println(F("AirSensor boot"));

  pinMode(kBuzzerPin, OUTPUT);
  digitalWrite(kBuzzerPin, LOW);
  pinMode(kBatterySensePin, INPUT);

  m_configStore.load(m_config);
  sanitizeConfig(m_config);

  Wire.begin(kBmeSdaPin, kBmeSclPin);
  initBmeIfNeeded(millis());
  initScd30IfNeeded(millis());

  m_connectivity.begin(m_config);
  m_state = State::WifiConnect;
  stopBuzzerTone();
}

void AirSensorApp::loop() {
  const uint32_t nowMs = millis();

  handleConnectivityEvents(nowMs);
  handleWifiConnectBeep(nowMs);
  updateStateMachine(nowMs);
  updateBuzzer(nowMs);
  updatePortalStatus(nowMs);
  printStatus(nowMs);

  delay(1);
}

void AirSensorApp::updateStateMachine(uint32_t nowMs) {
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
  sampleEnvironment(nowMs);
  applyCo2AlarmLogic(nowMs);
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

  if (m_scd30SensorOk) {
    const uint16_t intervalSec = sampleIntervalSeconds(m_config.sampleIntervalMs);
    if (!m_scd30.setMeasurementInterval(intervalSec)) {
      Serial.printf("SCD30 measurement interval update failed: %u s\n", intervalSec);
    }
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
  m_lastSample.rssi = m_connectivity.rssi();
  m_measurementReady = false;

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
    m_bmeSensorOk = false;
    return;
  }

  m_bmeSensorOk = true;
  m_lastSample.envOk = true;
  m_lastSample.temperatureC = temperatureC;
  m_lastSample.humidityPct = humidityPct;
  m_lastSample.pressureHpa = pressureHpa;

  if (!initScd30IfNeeded(nowMs)) {
    return;
  }

  if (!m_scd30.dataReady()) {
    return;
  }

  if (!m_scd30.read()) {
    m_scd30SensorOk = false;
    Serial.println(F("SCD30 read failed"));
    return;
  }

  if (isnan(m_scd30.CO2) || m_scd30.CO2 < 1.0f) {
    m_scd30SensorOk = false;
    Serial.println(F("SCD30 invalid CO2 reading"));
    return;
  }

  m_scd30SensorOk = true;
  m_lastSample.co2Ppm = static_cast<int>(lroundf(m_scd30.CO2));
  m_measurementReady = true;
}

void AirSensorApp::publishTelemetry(uint32_t nowMs) {
  if (nowMs - m_lastPublishAtMs >= m_config.publishIntervalMs && hasCompleteSample()) {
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
    status.envSensorOk = m_bmeSensorOk;
    status.bme280Ok = m_bmeSensorOk;
    status.scd30Ok = m_scd30SensorOk;
    status.measurementReady = hasCompleteSample();
    status.hasBattery = m_hasBatteryTelemetry;
    status.batteryVoltage = m_lastBatteryVoltage;
    status.batteryPercent = m_lastBatteryPercent;
    status.rssi = m_connectivity.rssi();
    status.uptimeMs = nowMs;
    status.sampleIntervalMs = m_config.sampleIntervalMs;
    status.publishIntervalMs = m_config.publishIntervalMs;
    status.statusIntervalMs = m_config.statusIntervalMs;
    status.mqEnabledMask = m_config.mqEnabledMask;
    status.buzzerEnabled = m_config.buzzerEnabled;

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

  uint32_t samplesMv[kBatterySampleCount] = {};
  uint32_t sumMv = 0;
  uint32_t minMv = UINT32_MAX;
  uint32_t maxMv = 0;
  uint8_t validSamples = 0;

  for (uint8_t sample = 0; sample < kBatterySampleCount; ++sample) {
    const uint32_t measuredMv = analogReadMilliVolts(kBatterySensePin);
    samplesMv[sample] = measuredMv;
    if (measuredMv == 0) {
      continue;
    }

    sumMv += measuredMv;
    minMv = measuredMv < minMv ? measuredMv : minMv;
    maxMv = measuredMv > maxMv ? measuredMv : maxMv;
    ++validSamples;
  }

  if (kBatteryDebugEnabled) {
    Serial.printf("Battery ADC pin=A0/D0 raw_mv=[");
    for (uint8_t sample = 0; sample < kBatterySampleCount; ++sample) {
      if (sample > 0) {
        Serial.print(',');
      }
      Serial.print(samplesMv[sample]);
    }
    Serial.println(']');
  }

  if (validSamples < 4 || maxMv == 0 || (maxMv - minMv) > kBatteryMaxSpreadMv) {
    if (kBatteryDebugEnabled) {
      const uint32_t spreadMv = (validSamples > 0 && maxMv >= minMv) ? (maxMv - minMv) : 0;
      Serial.printf(
          "Battery rejected: valid=%u min=%lu max=%lu spread=%lu max_allowed=%lu reason=%s\n",
          static_cast<unsigned>(validSamples), static_cast<unsigned long>(validSamples > 0 ? minMv : 0),
          static_cast<unsigned long>(maxMv), static_cast<unsigned long>(spreadMv),
          static_cast<unsigned long>(kBatteryMaxSpreadMv),
          validSamples < 4 ? "not_enough_samples" : (maxMv == 0 ? "all_zero" : "spread_too_high"));
    }
    return;
  }

  const float sensedVoltage = (static_cast<float>(sumMv) / validSamples) / 1000.0f;
  const float batteryVoltage = sensedVoltage * m_config.batteryDividerRatio;
  const float minExpectedVoltage =
      m_config.batteryEmptyVoltage > 0.2f ? (m_config.batteryEmptyVoltage - 0.2f) : m_config.batteryEmptyVoltage;
  const float maxExpectedVoltage = m_config.batteryFullVoltage + 0.8f;
  if (kBatteryDebugEnabled) {
    Serial.printf(
        "Battery computed: valid=%u avg_mv=%.1f sensed_v=%.3f divider=%.3f battery_v=%.3f expected=[%.3f..%.3f]\n",
        static_cast<unsigned>(validSamples), static_cast<float>(sumMv) / validSamples, sensedVoltage,
        m_config.batteryDividerRatio, batteryVoltage, minExpectedVoltage, maxExpectedVoltage);
  }
  if (batteryVoltage < minExpectedVoltage || batteryVoltage > maxExpectedVoltage) {
    if (kBatteryDebugEnabled) {
      Serial.println(F("Battery rejected: out_of_expected_range"));
    }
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
  if (kBatteryDebugEnabled) {
    Serial.printf("Battery accepted: vbat=%.3f pct=%d\n", batteryVoltage, batteryPercent);
  }
}

void AirSensorApp::updateBuzzer(uint32_t nowMs) {
  const bool forcedBeepOn = nowMs < m_forceBuzzerUntilAtMs;
  const bool patternBeepOn = updateCo2AlarmPattern(nowMs);
  const bool buzzerOn = forcedBeepOn || patternBeepOn;

  if (buzzerOn == m_buzzerToneActive) {
    return;
  }

  if (buzzerOn) {
    startBuzzerTone();
  } else {
    stopBuzzerTone();
  }
}

void AirSensorApp::startCo2AlarmPattern(uint32_t nowMs) {
  m_co2PatternActive = true;
  m_co2PatternIndex = 0;
  m_co2PatternStepStartedAtMs = nowMs;
}

bool AirSensorApp::updateCo2AlarmPattern(uint32_t nowMs) {
  if (!m_co2PatternActive) {
    return false;
  }

  if (!isBuzzerOutputEnabled()) {
    m_co2PatternActive = false;
    return false;
  }

  while (nowMs - m_co2PatternStepStartedAtMs >= kCo2AlarmPattern[m_co2PatternIndex]) {
    m_co2PatternStepStartedAtMs += kCo2AlarmPattern[m_co2PatternIndex];
    ++m_co2PatternIndex;
    if (m_co2PatternIndex >= kCo2AlarmPatternLength) {
      m_co2PatternActive = false;
      return false;
    }
  }

  return (m_co2PatternIndex % 2) == 0;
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

void AirSensorApp::applyCo2AlarmLogic(uint32_t nowMs) {
  if (!isBuzzerOutputEnabled() || !m_config.co2AlarmEnabled || !hasCompleteSample()) {
    return;
  }

  if (m_lastSample.co2Ppm < static_cast<int>(m_config.co2AlarmPpm)) {
    return;
  }

  if (m_co2PatternActive) {
    return;
  }

  // m_lastCo2AlarmAtMs == 0 means the alarm has not fired since boot yet.
  if (m_lastCo2AlarmAtMs != 0 && nowMs - m_lastCo2AlarmAtMs < kCo2AlarmRepeatMs) {
    return;
  }

  m_lastCo2AlarmAtMs = nowMs;
  startCo2AlarmPattern(nowMs);
  Serial.printf("CO2 alarm: %d ppm >= %u ppm\n", m_lastSample.co2Ppm, static_cast<unsigned>(m_config.co2AlarmPpm));
}

void AirSensorApp::updatePortalStatus(uint32_t nowMs) {
  PortalStatusSnapshot portalStatus;
  portalStatus.appState = stateLabel();
  portalStatus.backendError = m_backend.lastError();
  portalStatus.deviceUuid = m_config.deviceUuid;
  portalStatus.bme280Ok = m_bmeSensorOk;
  portalStatus.scd30Ok = m_scd30SensorOk;
  portalStatus.measurementReady = hasCompleteSample();
  portalStatus.accessTokenPresent = !m_config.accessToken.isEmpty();
  portalStatus.buzzerEnabled = m_config.buzzerEnabled;
  portalStatus.co2AlarmEnabled = m_config.co2AlarmEnabled;
  portalStatus.co2AlarmPpm = m_config.co2AlarmPpm;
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
      "state=%s wifi=%s ap=%s bme=%s scd30=%s ready=%s rssi=%d vbat=%.3f temp=%.2f hum=%.2f press=%.2f co2=%d uuid=%s\n",
      stateLabel(), m_connectivity.isStationConnected() ? "up" : "down", m_connectivity.isAccessPointActive() ? "on" : "off",
      m_bmeSensorOk ? "yes" : "no", m_scd30SensorOk ? "yes" : "no", hasCompleteSample() ? "yes" : "no",
      m_connectivity.rssi(), m_lastBatteryVoltage, m_lastSample.temperatureC, m_lastSample.humidityPct,
      m_lastSample.pressureHpa, m_lastSample.co2Ppm,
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
  Serial.printf("  alert_co2_enabled=%s\n", m_config.co2AlarmEnabled ? "true" : "false");
  Serial.printf("  alert_co2_weak=%u\n", static_cast<unsigned>(m_config.co2AlarmPpm));
  Serial.printf("  device_uuid=%s\n", m_config.deviceUuid.length() > 0 ? m_config.deviceUuid.c_str() : "-");
}

void AirSensorApp::clearAccessToken() {
  m_config.accessToken = "";
  m_config.accessTokenExpiresInSec = 0;
  m_config.accessTokenIssuedAtMs = 0;
}

bool AirSensorApp::initBmeIfNeeded(uint32_t nowMs) {
  if (m_bmeSensorOk) {
    return true;
  }

  if (nowMs - m_lastBmeInitAttemptAtMs < kSensorInitRetryMs && m_lastBmeInitAttemptAtMs != 0) {
    return false;
  }

  m_lastBmeInitAttemptAtMs = nowMs;
  m_bmeSensorOk = m_bme.begin(kBmePrimaryAddress, &Wire) || m_bme.begin(kBmeSecondaryAddress, &Wire);
  if (m_bmeSensorOk) {
    Serial.println(F("BME280 ready"));
  } else {
    Serial.println(F("BME280 not detected, scanning I2C bus"));
    logI2cScan();
  }
  return m_bmeSensorOk;
}

bool AirSensorApp::initScd30IfNeeded(uint32_t nowMs) {
  if (m_scd30SensorOk) {
    return true;
  }

  if (nowMs - m_lastScd30InitAttemptAtMs < kSensorInitRetryMs && m_lastScd30InitAttemptAtMs != 0) {
    return false;
  }

  m_lastScd30InitAttemptAtMs = nowMs;
  m_scd30SensorOk = m_scd30.begin(kScd30Address, &Wire);
  if (!m_scd30SensorOk) {
    Serial.println(F("SCD30 not detected, scanning I2C bus"));
    logI2cScan();
    return false;
  }

  const uint16_t intervalSec = sampleIntervalSeconds(m_config.sampleIntervalMs);
  if (!m_scd30.startContinuousMeasurement()) {
    Serial.println(F("SCD30 continuous measurement start failed"));
  }
  if (!m_scd30.setMeasurementInterval(intervalSec)) {
    Serial.printf("SCD30 measurement interval set failed: %u s\n", intervalSec);
  }

  Serial.println(F("SCD30 ready"));
  return true;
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
    if (address == kScd30Address) {
      Serial.println(F(" (SCD30)"));
      continue;
    }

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

bool AirSensorApp::isBuzzerOutputEnabled() const {
  return m_config.buzzerEnabled;
}

bool AirSensorApp::hasCompleteSample() const {
  return m_measurementReady && m_lastSample.envOk && m_lastSample.co2Ppm >= 0;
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
