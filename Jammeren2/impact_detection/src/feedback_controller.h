#pragma once

#include <Arduino.h>

#include <Adafruit_NeoPixel.h>

#include "board_pins.h"
#include "impact_types.h"

class FeedbackController {
 public:
  void begin();
  void setWifiWaiting(bool waiting);
  void showCalibrationProgress(float progress);
  void triggerImpact(ImpactLevel level, bool buzzerEnabled);
  void showFatalError(bool on);
  void update();

 private:
  void updateBuzzer();

  Adafruit_NeoPixel m_pixels{2, kPinNeoPixel, NEO_GRB + NEO_KHZ800};
  bool m_wifiWaiting = false;
  uint32_t m_lightImpactUntilMs = 0;
  uint32_t m_strongImpactUntilMs = 0;
  uint32_t m_buzzerUntilMs = 0;
  bool m_buzzerActive = false;
};
