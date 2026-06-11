#pragma once

#include <Arduino.h>

#include <ICM45686.h>

#include "feedback_controller.h"
#include "impact_types.h"

class ImuMonitor {
 public:
  bool begin(uint16_t imuFreqHz);
  bool applyRate(uint16_t imuFreqHz);
  bool calibrate(uint16_t imuFreqHz, FeedbackController &feedback);
  bool poll(uint16_t imuFreqHz, float &accelMagnitudeG, float &temperatureC);

 private:
  void scanI2cBus();

  ICM456xx m_imu{Wire, 0};
  Vec3f m_gravityVector;
  bool m_ready = false;
};
