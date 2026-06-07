// IRController — production firmware
// ESP8266 (Wemos D1 mini) driving an Electra-protocol A/C over an IR LED (D2).
//
// Behaviour:
//   * Wi-Fi is provisioned with WiFiManager (captive portal "IRController-Setup"),
//     mirroring the authorization/connection flow used by the other devices.
//   * The device registers, waits to be claimed from the dashboard, authenticates
//     and pulls its configuration (default temperature, poll interval).
//   * It polls the backend command queue (POST /ir/commands/claim). Each pending
//     command is translated to an IR transmission using the same IRElectraAc
//     library/methods as the test firmware (iksketch.ino):
//       - "on"        -> power on with the cool/low-fan preset
//       - "off"       -> power off
//       - "set_temp"  -> set the requested temperature (16..30) and power on
//   * Polling doubles as the heartbeat (the server stamps last_seen on claim).

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <WiFiManager.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <ir_Electra.h>

// ─── Pins ──────────────────────────────────────────────────────────────────
const uint16_t SEND_PIN = D2;  // GPIO4 -> transistor -> IR LED

// ─── Backend ───────────────────────────────────────────────────────────────
static const char *kApiBaseUrl = "https://diplom.example.com/api/v1";
static const char *kDeviceType = "IRController";
static const char *kConfigFile = "/device.json";
static const uint16_t kHttpTimeoutMs = 10000;

// ─── Runtime configuration ─────────────────────────────────────────────────
struct IrConfig {
  int defaultTemp = 18;
  uint32_t pollIntervalMs = 3000;
};
IrConfig g_config;

// ─── Persisted identity ────────────────────────────────────────────────────
String g_deviceUuid;
String g_hardwareHash;
String g_accessToken;
uint32_t g_tokenIssuedAtMs = 0;
uint32_t g_tokenTtlSec = 0;
bool g_claimed = false;

// ─── IR ────────────────────────────────────────────────────────────────────
IRElectraAc ac(SEND_PIN);

void applyCoolPreset(int tempC) {
  ac.setPower(true);
  ac.setTemp(tempC);
  ac.setMode(kElectraAcCool);
  ac.setFan(kElectraAcFanLow);
  ac.setSwingV(false);
  ac.setSwingH(false);
}

// ─── Identity / hashing helpers ────────────────────────────────────────────
uint32_t crc32(const uint8_t *data, size_t length) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; ++b) {
      const uint32_t mask = -(crc & 1U);
      crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
    }
  }
  return ~crc;
}

String deviceStableId() {
  char buf[9];
  snprintf(buf, sizeof(buf), "%08X", ESP.getChipId());
  return String(buf);
}

String computeHardwareHash() { return String("v2:") + kDeviceType + ":" + deviceStableId(); }

String computeClaimHash() {
  const String seed = WiFi.SSID() + String(WiFi.psk().length());
  return String(crc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length()));
}

bool hasFreshToken() {
  if (g_accessToken.isEmpty() || g_tokenIssuedAtMs == 0 || g_tokenTtlSec == 0) return false;
  const uint32_t expiresAt = g_tokenIssuedAtMs + g_tokenTtlSec * 1000UL;
  return expiresAt > millis() + 30000UL;
}

// ─── Persistence ───────────────────────────────────────────────────────────
void loadIdentity() {
  if (!LittleFS.begin()) return;
  File f = LittleFS.open(kConfigFile, "r");
  if (!f) return;
  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, f) == DeserializationError::Ok) {
    g_deviceUuid = doc["uuid"].as<String>();
    g_hardwareHash = doc["hw_hash"].as<String>();
    g_claimed = doc["claimed"] | false;
  }
  f.close();
}

void saveIdentity() {
  File f = LittleFS.open(kConfigFile, "w");
  if (!f) return;
  StaticJsonDocument<512> doc;
  doc["uuid"] = g_deviceUuid;
  doc["hw_hash"] = g_hardwareHash;
  doc["claimed"] = g_claimed;
  serializeJson(doc, f);
  f.close();
}

// ─── HTTP helper ───────────────────────────────────────────────────────────
int httpSend(const char *method, const String &url, const String *token,
             const String &body, String &response) {
  response = "";
  if (WiFi.status() != WL_CONNECTED) return -1;

  std::unique_ptr<BearSSL::WiFiClientSecure> client(new BearSSL::WiFiClientSecure);
  client->setInsecure();
  client->setBufferSizes(2048, 1024);

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  if (!http.begin(*client, url)) return -2;

  http.addHeader("Content-Type", "application/json");
  if (token && !token->isEmpty()) http.addHeader("Authorization", String("Bearer ") + *token);

  int status;
  if (strcmp(method, "GET") == 0) status = http.GET();
  else status = http.sendRequest(method, body);
  if (status > 0) response = http.getString();
  http.end();
  return status;
}

// ─── Backend flow ──────────────────────────────────────────────────────────
bool registerDevice() {
  g_hardwareHash = computeHardwareHash();
  StaticJsonDocument<384> req;
  req["type"] = kDeviceType;
  req["hash"] = g_hardwareHash;
  req["claim_hash"] = computeClaimHash();
  req["hardware_identity"] = String("esp8266:") + deviceStableId();
  String body; serializeJson(req, body);

  String resp;
  int status = httpSend("POST", String(kApiBaseUrl) + "/devices/register", nullptr, body, resp);
  if (status < 200 || status >= 300) { Serial.printf("[reg] HTTP %d\n", status); return false; }

  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, resp)) return false;
  JsonObjectConst data = doc["data"];
  const char *uuid = data["uuid"] | "";
  if (!uuid[0]) return false;
  g_deviceUuid = uuid;

  const char *tok = data["access_token"] | "";
  if (tok[0]) {
    g_accessToken = tok;
    g_tokenTtlSec = data["access_expires_in"] | 0;
    g_tokenIssuedAtMs = millis();
    g_claimed = true;
  } else {
    g_claimed = false;
  }
  saveIdentity();
  return true;
}

bool authenticate() {
  if (g_deviceUuid.isEmpty()) return false;
  const String current = computeHardwareHash();

  StaticJsonDocument<384> req;
  req["device_uuid"] = g_deviceUuid;
  req["claim_hash"] = computeClaimHash();
  req["hardware_hash"] = g_hardwareHash.isEmpty() ? current : g_hardwareHash;
  if (!g_hardwareHash.isEmpty() && g_hardwareHash != current) req["next_hardware_hash"] = current;
  String body; serializeJson(req, body);

  String resp;
  int status = httpSend("POST", String(kApiBaseUrl) + "/devices/auth", nullptr, body, resp);
  if (status == 403) { g_claimed = false; saveIdentity(); return false; }
  if (status == 404 || status == 409 || status == 422) {
    g_deviceUuid = ""; g_hardwareHash = ""; g_claimed = false; saveIdentity(); return false;
  }
  if (status < 200 || status >= 300) return false;

  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, resp)) return false;
  const char *tok = doc["data"]["access_token"] | "";
  if (!tok[0]) return false;
  g_accessToken = tok;
  g_tokenTtlSec = doc["data"]["access_expires_in"] | 0;
  g_tokenIssuedAtMs = millis();
  g_claimed = true;
  g_hardwareHash = current;
  saveIdentity();
  return true;
}

void fetchConfig() {
  if (g_deviceUuid.isEmpty() || g_accessToken.isEmpty()) return;
  String resp;
  int status = httpSend("GET", String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/config",
                        &g_accessToken, "", resp);
  if (status == 401) { g_accessToken = ""; return; }
  if (status < 200 || status >= 300) return;

  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, resp)) return;
  JsonObjectConst cfg = doc["data"]["configuration"];
  if (cfg.isNull()) return;
  if (cfg.containsKey("default_temp")) g_config.defaultTemp = cfg["default_temp"].as<int>();
  if (cfg.containsKey("poll_interval_ms")) g_config.pollIntervalMs = cfg["poll_interval_ms"].as<uint32_t>();
  if (g_config.pollIntervalMs < 1000) g_config.pollIntervalMs = 1000;
}

void executeCommand(const char *command, int temperature) {
  if (strcmp(command, "on") == 0) {
    applyCoolPreset(g_config.defaultTemp);
    ac.send();
    Serial.println("[IR] power ON");
  } else if (strcmp(command, "off") == 0) {
    ac.setPower(false);
    ac.send();
    Serial.println("[IR] power OFF");
  } else if (strcmp(command, "set_temp") == 0) {
    int t = temperature;
    if (t < 16 || t > 30) t = g_config.defaultTemp;
    applyCoolPreset(t);
    ac.send();
    Serial.printf("[IR] set temp %d\n", t);
  }
}

void pollCommands() {
  if (g_accessToken.isEmpty()) return;
  String resp;
  int status = httpSend("POST", String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/ir/commands/claim",
                        &g_accessToken, "{}", resp);
  if (status == 401) { g_accessToken = ""; return; }
  if (status < 200 || status >= 300) return;

  StaticJsonDocument<2048> doc;
  if (deserializeJson(doc, resp)) return;
  JsonArrayConst commands = doc["data"].as<JsonArrayConst>();
  for (JsonObjectConst cmd : commands) {
    const char *command = cmd["command"] | "";
    int temperature = cmd["temperature"] | g_config.defaultTemp;
    if (command[0]) executeCommand(command, temperature);
    delay(150);  // small gap between IR frames
  }
}

void ensureBackendSession() {
  if (hasFreshToken()) return;
  if (g_deviceUuid.isEmpty()) { if (!registerDevice()) return; }
  if (!g_claimed || !authenticate()) {
    if (g_deviceUuid.isEmpty()) registerDevice();
    else authenticate();
  }
  if (hasFreshToken()) fetchConfig();
}

// ─── Setup / loop ──────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== IRController ===");

  ac.begin();
  applyCoolPreset(g_config.defaultTemp);  // preset, not transmitted yet

  loadIdentity();

  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  if (wm.autoConnect("IRController-Setup")) {
    Serial.printf("[WiFi] OK %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("[WiFi] portal timeout, will retry");
  }

  ensureBackendSession();
}

uint32_t g_lastPoll = 0;

void loop() {
  const uint32_t now = millis();
  if (WiFi.status() != WL_CONNECTED) { delay(500); return; }
  if (!hasFreshToken()) ensureBackendSession();

  if (now - g_lastPoll >= g_config.pollIntervalMs) {
    g_lastPoll = now;
    pollCommands();
  }
}
