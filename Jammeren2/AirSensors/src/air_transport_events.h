#pragma once

#include <ArduinoJson.h>

class ConnectivityEvents {
 public:
  virtual ~ConnectivityEvents() = default;
  virtual void onPortalConfigUpdated() = 0;
  virtual void onRegistrationMessage(JsonObjectConst root) = 0;
  virtual void onSetupMessage(JsonObjectConst root) = 0;
};
