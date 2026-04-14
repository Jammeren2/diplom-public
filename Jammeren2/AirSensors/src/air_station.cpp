#include "air_station.h"

#include <Wire.h>

namespace {

constexpr uint8_t kAnalogSamples = 8;

uint8_t clampPercent(float value) {
  if (value <= 0.0f) {
    return 0;
  }
  if (value >= 100.0f) {
    return 100;
  }
  return static_cast<uint8_t>(value + 0.5f);
}

}  // namespace

void AirStation::begin() {
  Wire.begin(kAirI2cSdaPin, kAirI2cSclPin);
  Wire.setClock(400000);

  m_bmeAvailable = m_bme.begin(kAirBmeAddressPrimary, &Wire) || m_bme.begin(kAirBmeAddressSecondary, &Wire);
  if (m_bmeAvailable) {
    m_bme.setSampling(Adafruit_BME280::MODE_NORMAL, Adafruit_BME280::SAMPLING_X2, Adafruit_BME280::SAMPLING_X16,
                      Adafruit_BME280::SAMPLING_X16, Adafruit_BME280::FILTER_X16,
                      Adafruit_BME280::STANDBY_MS_500);
  } else {
    Serial.println(F("BME280 not detected, environment data disabled"));
  }

  setupAdc();

  for (size_t index = 0; index < kMaxMqSensors; ++index) {
    m_mqReadings[index].label = kMqChannels[index].label;
    m_mqReadings[index].pin = kMqChannels[index].analogPin;
    m_mqReadings[index].available = kMqChannels[index].enabledByDefault && kMqChannels[index].analogPin >= 0;
  }
}

bool AirStation::poll(uint32_t intervalMs, float batteryDividerRatio, float batteryEmptyVoltage, float batteryFullVoltage) {
  if (millis() - m_lastSampleAtMs < intervalMs) {
    return false;
  }

  m_lastSampleAtMs = millis();
  readEnvironment();
  readBattery(batteryDividerRatio, batteryEmptyVoltage, batteryFullVoltage);
  readMqSensors();
  return true;
}

const EnvironmentReading &AirStation::environment() const {
  return m_environment;
}

const BatteryReading &AirStation::battery() const {
  return m_battery;
}

const MqReading *AirStation::mqReadings() const {
  return m_mqReadings;
}

size_t AirStation::mqCount() const {
  return kMaxMqSensors;
}

bool AirStation::isEnvironmentAvailable() const {
  return m_bmeAvailable;
}

void AirStation::setupAdc() {
#if defined(ARDUINO_ARCH_ESP32)
  analogReadResolution(12);
#if defined(ADC_ATTEN_DB_12)
  analogSetAttenuation(ADC_ATTEN_DB_12);
#elif defined(ADC_11db)
  analogSetAttenuation(ADC_11db);
#endif
#endif

  if (kBatteryAdcPin >= 0) {
    pinMode(kBatteryAdcPin, INPUT);
  }

  for (size_t index = 0; index < kMaxMqSensors; ++index) {
    if (kMqChannels[index].enabledByDefault && kMqChannels[index].analogPin >= 0) {
      pinMode(kMqChannels[index].analogPin, INPUT);
    }
  }
}

void AirStation::readEnvironment() {
  if (!m_bmeAvailable) {
    m_environment.available = false;
    return;
  }

  m_environment.temperatureC = m_bme.readTemperature();
  m_environment.humidityPct = m_bme.readHumidity();
  m_environment.pressureHpa = m_bme.readPressure() / 100.0f;
  m_environment.available =
      isfinite(m_environment.temperatureC) && isfinite(m_environment.humidityPct) && isfinite(m_environment.pressureHpa);
}

void AirStation::readBattery(float batteryDividerRatio, float batteryEmptyVoltage, float batteryFullVoltage) {
  if (kBatteryAdcPin < 0) {
    m_battery.available = false;
    return;
  }

  const uint16_t millivolts = averageAnalogMilliVolts(kBatteryAdcPin, kAnalogSamples);
  const float voltageV = (static_cast<float>(millivolts) * batteryDividerRatio) / 1000.0f;
  const float percent = ((voltageV - batteryEmptyVoltage) / (batteryFullVoltage - batteryEmptyVoltage)) * 100.0f;

  m_battery.available = millivolts > 0;
  m_battery.milliVolts = static_cast<uint16_t>(millivolts * batteryDividerRatio);
  m_battery.voltageV = voltageV;
  m_battery.percent = clampPercent(percent);
}

void AirStation::readMqSensors() {
  for (size_t index = 0; index < kMaxMqSensors; ++index) {
    MqReading &reading = m_mqReadings[index];
    if (!reading.available || reading.pin < 0) {
      continue;
    }

    reading.raw = averageAnalogRead(reading.pin, kAnalogSamples);
    reading.milliVolts = averageAnalogMilliVolts(reading.pin, kAnalogSamples);
    reading.percent = clampPercent((static_cast<float>(reading.milliVolts) / 3300.0f) * 100.0f);
  }
}

uint16_t AirStation::averageAnalogRead(int8_t pin, uint8_t samples) const {
  uint32_t accumulator = 0;
  for (uint8_t sample = 0; sample < samples; ++sample) {
    accumulator += static_cast<uint32_t>(analogRead(pin));
    delay(2);
  }
  return static_cast<uint16_t>(accumulator / samples);
}

uint16_t AirStation::averageAnalogMilliVolts(int8_t pin, uint8_t samples) const {
  uint32_t accumulator = 0;
  for (uint8_t sample = 0; sample < samples; ++sample) {
    accumulator += static_cast<uint32_t>(analogReadMilliVolts(pin));
    delay(2);
  }
  return static_cast<uint16_t>(accumulator / samples);
}
