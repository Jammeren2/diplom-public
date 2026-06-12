#include "feedback_controller.h"

#include <math.h>

namespace {

constexpr uint32_t kLightImpactEffectMs = 350;
constexpr uint32_t kStrongImpactEffectMs = 700;
constexpr uint32_t kBuzzerEffectMs = 180;
constexpr uint16_t kBuzzerToneHz = 3200;

float clampf(float value, float minValue, float maxValue) {
  if (value < minValue) {
    return minValue;
  }
  if (value > maxValue) {
    return maxValue;
  }
  return value;
}

uint32_t makeColor(Adafruit_NeoPixel &pixels, uint8_t red, uint8_t green, uint8_t blue) {
  return pixels.Color(red, green, blue);
}

uint32_t blendColor(Adafruit_NeoPixel &pixels, uint32_t first, uint32_t second, float mix) {
  mix = clampf(mix, 0.0f, 1.0f);

  const uint8_t r1 = static_cast<uint8_t>(first >> 16);
  const uint8_t g1 = static_cast<uint8_t>(first >> 8);
  const uint8_t b1 = static_cast<uint8_t>(first);
  const uint8_t r2 = static_cast<uint8_t>(second >> 16);
  const uint8_t g2 = static_cast<uint8_t>(second >> 8);
  const uint8_t b2 = static_cast<uint8_t>(second);

  const uint8_t red = static_cast<uint8_t>(r1 + (r2 - r1) * mix);
  const uint8_t green = static_cast<uint8_t>(g1 + (g2 - g1) * mix);
  const uint8_t blue = static_cast<uint8_t>(b1 + (b2 - b1) * mix);

  return makeColor(pixels, red, green, blue);
}

float pulse01(float periodMs, uint32_t nowMs) {
  const float phase = (static_cast<float>(nowMs % static_cast<uint32_t>(periodMs)) / periodMs) * 2.0f * PI;
  return 0.5f + 0.5f * sinf(phase);
}

void showSolid(Adafruit_NeoPixel &pixels, uint32_t firstColor, uint32_t secondColor) {
  pixels.setPixelColor(0, firstColor);
  pixels.setPixelColor(1, secondColor);
  pixels.show();
}

void showWifiWaiting(Adafruit_NeoPixel &pixels) {
  const uint32_t nowMs = millis();
  const float brightness = 0.15f + pulse01(1800.0f, nowMs) * 0.85f;
  const float hueMix = pulse01(2700.0f, nowMs);
  const uint32_t baseColor = blendColor(pixels, makeColor(pixels, 255, 0, 0), makeColor(pixels, 180, 0, 255), hueMix);
  const uint8_t red = static_cast<uint8_t>((baseColor >> 16) * brightness);
  const uint8_t green = static_cast<uint8_t>(((baseColor >> 8) & 0xFF) * brightness);
  const uint8_t blue = static_cast<uint8_t>((baseColor & 0xFF) * brightness);
  showSolid(pixels, makeColor(pixels, red, green, blue), makeColor(pixels, red, green, blue));
}

void showIdle(Adafruit_NeoPixel &pixels) {
  showSolid(pixels, makeColor(pixels, 0, 32, 0), makeColor(pixels, 0, 32, 0));
}

void showLightImpact(Adafruit_NeoPixel &pixels) {
  const float brightness = 0.25f + pulse01(350.0f, millis()) * 0.75f;
  const uint8_t red = static_cast<uint8_t>(255.0f * brightness);
  showSolid(pixels, makeColor(pixels, red, 0, 0), makeColor(pixels, 0, 12, 0));
}

void showStrongImpact(Adafruit_NeoPixel &pixels) {
  showSolid(pixels, makeColor(pixels, 255, 0, 0), makeColor(pixels, 255, 0, 0));
}

}  // namespace

void FeedbackController::begin() {
  // Drive the buzzer through the LEDC hardware PWM peripheral rather than tone()/
  // digitalWrite(). Once a tone is started the timer keeps the pin oscillating in
  // hardware, so the buzzer never stutters while the network task is blocked inside
  // an HTTP/TLS request. (ESP32 Arduino core 2.x channel-based LEDC API.)
  ledcSetup(kBuzzerLedcChannel, kBuzzerToneHz, 10);
  ledcAttachPin(kPinBuzzer, kBuzzerLedcChannel);
  ledcWrite(kBuzzerLedcChannel, 0);

  m_pixels.begin();
  m_pixels.setBrightness(64);
  showSolid(m_pixels, makeColor(m_pixels, 0, 0, 0), makeColor(m_pixels, 0, 0, 0));
}

void FeedbackController::setWifiWaiting(bool waiting) {
  m_wifiWaiting = waiting;
}

void FeedbackController::showCalibrationProgress(float progress) {
  const uint32_t calibrationColor =
      blendColor(m_pixels, makeColor(m_pixels, 255, 0, 0), makeColor(m_pixels, 0, 150, 0), progress);
  showSolid(m_pixels, calibrationColor, calibrationColor);
}

void FeedbackController::triggerImpact(ImpactLevel level, bool buzzerEnabled) {
  if (level == ImpactLevel::Strong) {
    m_strongImpactUntilMs = millis() + kStrongImpactEffectMs;
    if (buzzerEnabled) {
      m_buzzerUntilMs = millis() + kBuzzerEffectMs;
    }
  } else if (level == ImpactLevel::Light && millis() >= m_strongImpactUntilMs) {
    m_lightImpactUntilMs = millis() + kLightImpactEffectMs;
  }
}

void FeedbackController::showFatalError(bool on) {
  const uint32_t errorColor = on ? makeColor(m_pixels, 255, 0, 0) : makeColor(m_pixels, 0, 0, 0);
  showSolid(m_pixels, errorColor, errorColor);
  ledcWrite(kBuzzerLedcChannel, 0);
  m_buzzerActive = false;
}

void FeedbackController::updateBuzzer() {
  const bool shouldSound = millis() < m_buzzerUntilMs;
  if (shouldSound == m_buzzerActive) {
    return;
  }

  if (shouldSound) {
    ledcWriteTone(kBuzzerLedcChannel, kBuzzerToneHz);
  } else {
    ledcWrite(kBuzzerLedcChannel, 0);
  }
  m_buzzerActive = shouldSound;
}

void FeedbackController::update() {
  if (m_wifiWaiting) {
    showWifiWaiting(m_pixels);
  } else if (millis() < m_strongImpactUntilMs) {
    showStrongImpact(m_pixels);
  } else if (millis() < m_lightImpactUntilMs) {
    showLightImpact(m_pixels);
  } else {
    showIdle(m_pixels);
  }

  updateBuzzer();
}
