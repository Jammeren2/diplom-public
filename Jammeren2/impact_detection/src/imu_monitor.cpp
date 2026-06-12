#include "imu_monitor.h"

#include <Wire.h>
#include <math.h>

#include "board_pins.h"

namespace {

// The ICM456xx is constructed with lsb=0, so the driver talks to 0x68.
constexpr uint8_t kImuI2cAddress = 0x68;

constexpr uint16_t kAccelFsrG = 16;
constexpr uint16_t kGyroFsrDps = 2000;
constexpr float kAccelCountsPerG = 32768.0f / kAccelFsrG;
constexpr uint32_t kCalibrationDurationMs = 1000;
constexpr float kGravityFastAlpha = 0.12f;
constexpr float kGravitySlowAlpha = 0.005f;
constexpr float kGravityMagnitudeToleranceG = 0.20f;

}  // namespace

bool ImuMonitor::begin(uint16_t imuFreqHz) {
  Wire.begin(kPinI2cSda, kPinI2cScl);
  Wire.setClock(400000);

  // Probe the IMU before handing control to the vendor driver. Its i2c_read()
  // callback spins in `while (offset < rlen)` with no timeout and no yield(), so
  // if the sensor never ACKs (absent, miswired, or wrong address) begin() never
  // returns and the task-watchdog reboots us in a loop. A quick endTransmission()
  // probe turns that hang into a clean, reportable failure.
  Wire.beginTransmission(kImuI2cAddress);
  if (Wire.endTransmission() != 0) {
    Serial.print(F("IMU not found at 0x"));
    Serial.println(kImuI2cAddress, HEX);
    scanI2cBus();
    return false;
  }

  if (m_imu.begin() != 0) {
    return false;
  }

  m_ready = true;
  return applyRate(imuFreqHz);
}

void ImuMonitor::scanI2cBus() {
  uint8_t found = 0;
  for (uint8_t address = 1; address < 127; ++address) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) {
      Serial.print(F("  I2C device at 0x"));
      Serial.println(address, HEX);
      ++found;
    }
    yield();
  }
  if (found == 0) {
    Serial.println(F("  No I2C devices responded (check SDA=GPIO6, SCL=GPIO7, power, pull-ups)"));
  }
}

bool ImuMonitor::applyRate(uint16_t imuFreqHz) {
  if (!m_ready) {
    return false;
  }

  m_imu.stopAccel();
  m_imu.stopGyro();
  const int accelResult = m_imu.startAccel(imuFreqHz, kAccelFsrG);
  const int gyroResult = m_imu.startGyro(imuFreqHz, kGyroFsrDps);
  delay(50);
  return accelResult == 0 && gyroResult == 0;
}

bool ImuMonitor::calibrate(uint16_t imuFreqHz, FeedbackController &feedback) {
  if (!m_ready) {
    return false;
  }

  const uint32_t startedAtMs = millis();
  const uint32_t sampleIntervalMs = imuFreqHz == 0 ? 10 : max<uint32_t>(1U, 1000U / imuFreqHz);
  uint32_t lastSampleAtMs = 0;
  Vec3f sum;
  uint16_t samples = 0;

  while (millis() - startedAtMs < kCalibrationDurationMs) {
    const float progress =
        static_cast<float>(millis() - startedAtMs) / static_cast<float>(kCalibrationDurationMs);
    feedback.showCalibrationProgress(progress);

    if (millis() - lastSampleAtMs >= sampleIntervalMs) {
      inv_imu_sensor_data_t sensorData{};
      if (m_imu.getDataFromRegisters(sensorData) == 0) {
        sum.x += sensorData.accel_data[0];
        sum.y += sensorData.accel_data[1];
        sum.z += sensorData.accel_data[2];
        ++samples;
      }
      lastSampleAtMs = millis();
    }

    delay(1);
    yield();
  }

  if (samples == 0) {
    return false;
  }

  m_gravityVector.x = sum.x / samples;
  m_gravityVector.y = sum.y / samples;
  m_gravityVector.z = sum.z / samples;
  feedback.showCalibrationProgress(1.0f);
  delay(60);
  return true;
}

bool ImuMonitor::poll(uint16_t imuFreqHz, float &accelMagnitudeG, float &temperatureC) {
  if (!m_ready) {
    return false;
  }

  static uint32_t lastSampleAtUs = 0;
  const uint32_t intervalUs = imuFreqHz == 0 ? 10000UL : 1000000UL / imuFreqHz;
  const uint32_t nowUs = micros();

  if (static_cast<uint32_t>(nowUs - lastSampleAtUs) < intervalUs) {
    return false;
  }
  lastSampleAtUs = nowUs;

  inv_imu_sensor_data_t sensorData{};
  if (m_imu.getDataFromRegisters(sensorData) != 0) {
    return false;
  }

  Vec3f rawAccel;
  rawAccel.x = static_cast<float>(sensorData.accel_data[0]);
  rawAccel.y = static_cast<float>(sensorData.accel_data[1]);
  rawAccel.z = static_cast<float>(sensorData.accel_data[2]);

  const float dx = rawAccel.x - m_gravityVector.x;
  const float dy = rawAccel.y - m_gravityVector.y;
  const float dz = rawAccel.z - m_gravityVector.z;
  accelMagnitudeG = sqrtf(dx * dx + dy * dy + dz * dz) / kAccelCountsPerG;
  temperatureC = sensorData.temp_data / 128.0f + 25.0f;

  const float rawMagnitudeG = sqrtf(rawAccel.x * rawAccel.x + rawAccel.y * rawAccel.y + rawAccel.z * rawAccel.z) /
                              kAccelCountsPerG;
  const bool looksLikeGravityOnly = fabsf(rawMagnitudeG - 1.0f) <= kGravityMagnitudeToleranceG;
  const float alpha = looksLikeGravityOnly ? kGravityFastAlpha : kGravitySlowAlpha;

  m_gravityVector.x += (rawAccel.x - m_gravityVector.x) * alpha;
  m_gravityVector.y += (rawAccel.y - m_gravityVector.y) * alpha;
  m_gravityVector.z += (rawAccel.z - m_gravityVector.z) * alpha;
  return true;
}
