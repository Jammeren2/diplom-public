#pragma once

#include <Arduino.h>

#include <Adafruit_BME280.h>

#include "air_hardware_profile.h"

struct EnvironmentReading {
  bool available = false;
  float temperatureC = NAN;
  float humidityPct = NAN;
  float pressureHpa = NAN;
};

struct BatteryReading {
  bool available = false;
  float voltageV = NAN;
  uint8_t percent = 0;
  uint16_t milliVolts = 0;
};

struct MqReading {
  bool available = false;
  const char *label = "";
  int8_t pin = -1;
  uint16_t raw = 0;
  uint16_t milliVolts = 0;
  uint8_t percent = 0;
};

class AirStation {
 public:
  void begin();
  bool poll(uint32_t intervalMs, float batteryDividerRatio, float batteryEmptyVoltage, float batteryFullVoltage);

  const EnvironmentReading &environment() const;
  const BatteryReading &battery() const;
  const MqReading *mqReadings() const;
  size_t mqCount() const;
  bool isEnvironmentAvailable() const;

 private:
  void setupAdc();
  void readEnvironment();
  void readBattery(float batteryDividerRatio, float batteryEmptyVoltage, float batteryFullVoltage);
  void readMqSensors();
  uint16_t averageAnalogRead(int8_t pin, uint8_t samples) const;
  uint16_t averageAnalogMilliVolts(int8_t pin, uint8_t samples) const;

  Adafruit_BME280 m_bme;
  bool m_bmeAvailable = false;
  uint32_t m_lastSampleAtMs = 0;
  EnvironmentReading m_environment;
  BatteryReading m_battery;
  MqReading m_mqReadings[kMaxMqSensors];
};

