#pragma once

#include <Arduino.h>

constexpr size_t kApiBaseUrlLength = 96;
constexpr size_t kUuidLength = 40;
constexpr size_t kAccessTokenLength = 384;
constexpr size_t kHardwareHashLength = 128;
constexpr size_t kApiPathLength = 128;
constexpr size_t kPayloadLength = 512;

constexpr uint16_t kDefaultImuFreqHz = 400;
constexpr float kDefaultLightThresholdG = 0.55f;
constexpr float kDefaultStrongThresholdG = 2.0f;

// Pre-provisioned device identity. The device skips registration and authenticates
// with this UUID + hardware hash, so both must match the backend record for this
// device (the server returns 409 if the hardware hash does not match).
constexpr char kDefaultUuid[] = "d038780a-7fc3-4dbb-aead-94069d3bce3c";
constexpr char kDeviceHardwareHash[] = "v2:ImpactDetector:5D9A44";

struct DeviceConfig {
  char apiBaseUrl[kApiBaseUrlLength] = "https://diplom.example.com/api/v1";
  char uuid[kUuidLength] = "d038780a-7fc3-4dbb-aead-94069d3bce3c";
  char accessToken[kAccessTokenLength] = "";
  char registeredHardwareHash[kHardwareHashLength] = "v2:ImpactDetector:5D9A44";
  uint16_t imuFreqHz = kDefaultImuFreqHz;
  float lightThresholdG = kDefaultLightThresholdG;
  float strongThresholdG = kDefaultStrongThresholdG;
  bool buzzerEnabled = true;
};

template <size_t N>
inline void copyCString(char (&destination)[N], const char *source) {
  if (!source) {
    destination[0] = '\0';
    return;
  }

  strncpy(destination, source, N - 1);
  destination[N - 1] = '\0';
}

bool equalsIgnoreCase(const char *left, const char *right);
void sanitizeConfig(DeviceConfig &config);

class DeviceConfigStore {
 public:
  void loadDefaults(DeviceConfig &config) const;
  bool load(DeviceConfig &config);
  bool save(const DeviceConfig &config);

 private:
  bool ensureFsReady();

  bool m_fsReady = false;
};
