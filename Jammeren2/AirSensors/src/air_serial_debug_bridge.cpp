#include "air_serial_debug_bridge.h"

void AirSerialDebugBridge::begin(AirDeviceConfig &config, ConnectivityEvents &events) {
  m_config = &config;
  m_events = &events;
  m_buffer.reserve(768);
  Serial.println(F("{\"transport\":\"serial\",\"message\":\"debug_mode_ready\"}"));
}

void AirSerialDebugBridge::loop() {
  while (Serial.available() > 0) {
    const char ch = static_cast<char>(Serial.read());
    if (ch == '\r') {
      continue;
    }

    if (ch == '\n') {
      if (m_buffer.length() > 0) {
        handleIncomingLine(m_buffer);
        m_buffer = "";
      }
      continue;
    }

    if (m_buffer.length() < kPayloadLength - 1) {
      m_buffer += ch;
    }
  }
}

bool AirSerialDebugBridge::isWifiWaiting() const {
  return false;
}

bool AirSerialDebugBridge::isMqttConnected() {
  return true;
}

int AirSerialDebugBridge::wifiRssi() const {
  return 0;
}

void AirSerialDebugBridge::refreshSubscriptions() {}

bool AirSerialDebugBridge::publishDocument(const char *topic, JsonDocument &document) {
  StaticJsonDocument<kPayloadLength> envelope;
  envelope["transport"] = "serial";
  envelope["topic"] = topic;
  envelope["payload"].set(document.as<JsonVariantConst>());
  serializeJson(envelope, Serial);
  Serial.println();
  return true;
}

void AirSerialDebugBridge::handleIncomingLine(const String &line) {
  StaticJsonDocument<kPayloadLength> document;
  const DeserializationError error = deserializeJson(document, line);
  if (error) {
    StaticJsonDocument<192> response;
    response["transport"] = "serial";
    response["message"] = "parse_error";
    response["detail"] = error.c_str();
    serializeJson(response, Serial);
    Serial.println();
    return;
  }

  JsonObjectConst root = document.as<JsonObjectConst>();
  JsonVariantConst payloadVariant = root["payload"];
  const char *topic = root["topic"] | "";
  if (!payloadVariant.isNull() && payloadVariant.is<JsonObjectConst>()) {
    root = payloadVariant.as<JsonObjectConst>();
  }

  const char *message = root["message"] | "";
  if (m_config && m_config->uuid[0] == '\0') {
    m_events->onRegistrationMessage(root);
    return;
  }

  if (equalsIgnoreCase(message, "setup") || equalsIgnoreCase(message, "SetUp") || strstr(topic, "/setup") != nullptr ||
      strstr(topic, "/config") != nullptr) {
    m_events->onSetupMessage(root);
  }
}
