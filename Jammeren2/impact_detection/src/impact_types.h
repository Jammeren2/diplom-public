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
