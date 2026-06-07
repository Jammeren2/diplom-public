#pragma once

#include <Arduino.h>

struct Vec3f {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
};

enum class ImpactLevel : uint8_t {
  None,
  Light,
  Strong,
};

// Снапшот для локального веб-сервера и серийного моста
struct ImpactStatusSnapshot {
  float accelG = 0.0f;
  float temperatureC = 0.0f;
  float batteryVoltage = 0.0f;
  int rssi = 0;
  uint32_t uptimeMs = 0;
  bool buzzerEnabled = true;
  float lightThresholdG = 0.55f;
  float strongThresholdG = 2.0f;
  uint16_t imuFreqHz = 400;
};
