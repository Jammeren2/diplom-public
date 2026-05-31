// WaterLeakSensor (WaterTempSensor) — production firmware
// ESP8266 (Wemos D1 mini) + BME280/BMP280 + HW-038 leak probe + piezo buzzer.
//
// Behaviour:
//   * На первом включении поднимается точка доступа "WaterLeak-Setup".
//     Подключитесь к ней, откройте браузер (192.168.4.1), введите SSID и
//     пароль своей сети — устройство сохранит их в WiFiManager и больше не
//     будет поднимать портал при последующих перезагрузках.
//     Чтобы сбросить Wi-Fi настройки — удерживайте кнопку D3 (GPIO0) при
//     старте или нажмите кнопку на странице настроек (http://<IP>/).
//   * В штатном режиме по адресу http://<IP>/ доступен веб-интерфейс
//     (логин admin / пароль admin) со статусом устройства и кнопкой
//     смены Wi-Fi без физического доступа к устройству.
//   * The device registers, waits to be claimed from the dashboard, authenticates
//     and pulls its configuration (thresholds, sample interval, buzzer enable).
//   * Every sample interval it reads temperature/humidity/pressure and the
//     HW-038 ADC. When a reading crosses a configured threshold it raises an
//     alarm: it plays the matching buzzer tune and POSTs a leak/temperature
//     event to the server. The server then pushes a capture command to any
//     linked MotionCamera.
//   * A status heartbeat is published periodically so the dashboard sees the
//     latest readings and keeps the device "online".
//   * Wi-Fi watchdog: if the connection is lost for more than 120 seconds,
//     the device restarts and raises the config portal again.

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WebServer.h>
#include <WiFiClientSecureBearSSL.h>
#include <WiFiManager.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_Sensor.h>
#include <ArduinoJson.h>
#include <LittleFS.h>

// ─── Pins ──────────────────────────────────────────────────────────────────
#define PIN_BUZZER D6   // piezo buzzer
#define PIN_LEAK   A0   // HW-038 analog leak probe
#define I2C_SCL    D1   // GPIO5
#define I2C_SDA    D2   // GPIO4
// D3 = GPIO0 — BOOT/FLASH button, used as "force portal" pin (active LOW)

// ─── Local HTTP admin server ────────────────────────────────────────────────
static const char *kAdminUser = "admin";
static const char *kAdminPass = "admin";
ESP8266WebServer g_httpServer(80);

// ─── Backend ───────────────────────────────────────────────────────────────
static const char *kApiBaseUrl = "https://diplom.example.com/api/v1";
static const char *kDeviceType = "WaterLeakSensor";
static const char *kConfigFile = "/device.json";
static const uint16_t kHttpTimeoutMs = 10000;

// ─── Runtime configuration (overridden by the server) ──────────────────────
struct LeakConfig {
  float tempMin = 18.0f;
  float tempMax = 33.0f;
  float pressureMin = 700.0f;
  float pressureMax = 800.0f;
  int leakAdcThreshold = 100;
  uint32_t sampleIntervalMs = 5000;
  bool buzzerEnabled = true;
};

LeakConfig g_config;

// ─── Persisted identity ────────────────────────────────────────────────────
String g_deviceUuid;
String g_hardwareHash;
String g_accessToken;
uint32_t g_tokenIssuedAtMs = 0;
uint32_t g_tokenTtlSec = 0;
bool g_claimed = false;

// ─── State ─────────────────────────────────────────────────────────────────
bool g_forcePortal = false;
uint32_t g_wifiLostMs = 0;

// ─── Sensors ───────────────────────────────────────────────────────────────
Adafruit_BME280 bme;
Adafruit_BMP280 bmp;
enum SensorType { SENSOR_NONE, SENSOR_BME280, SENSOR_BMP280 };
SensorType g_sensorType = SENSOR_NONE;

// ─── Buzzer tunes (kept from the test firmware) ─────────────────────────────
void beepWifiConnected() {
  if (!g_config.buzzerEnabled) return;
  tone(PIN_BUZZER, 880, 120);  delay(160);
  tone(PIN_BUZZER, 1320, 180); delay(220);
  noTone(PIN_BUZZER);
}

void beepTemperatureAlert() {
  if (!g_config.buzzerEnabled) return;
  for (int i = 0; i < 3; i++) { tone(PIN_BUZZER, 2000, 100); delay(150); }
  noTone(PIN_BUZZER);
}

void beepLeakAlert() {
  if (!g_config.buzzerEnabled) return;
  const int dot = 80, dash = 240, gap = 100, letter = 300;
  auto dot_ = [&] { tone(PIN_BUZZER, 2500, dot);  delay(dot + gap); };
  auto dash_ = [&] { tone(PIN_BUZZER, 2500, dash); delay(dash + gap); };
  dot_(); dot_(); dot_();    delay(letter);
  dash_(); dash_(); dash_(); delay(letter);
  dot_(); dot_(); dot_();
  noTone(PIN_BUZZER);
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

String computeHardwareHash() {
  return String("v2:") + kDeviceType + ":" + deviceStableId();
}

String computeClaimHash() {
  const String seed = WiFi.SSID() + String(WiFi.psk().length());
  return String(crc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length()));
}

bool hasFreshToken() {
  if (g_accessToken.isEmpty() || g_tokenIssuedAtMs == 0 || g_tokenTtlSec == 0) return false;
  const uint32_t expiresAt = g_tokenIssuedAtMs + g_tokenTtlSec * 1000UL;
  return expiresAt > millis() + 30000UL;  // 30 s skew
}

// ─── Persistence (LittleFS) ────────────────────────────────────────────────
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

// ─── HTTP helpers ──────────────────────────────────────────────────────────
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
  if (strcmp(method, "GET") == 0) {
    status = http.GET();
  } else {
    status = http.sendRequest(method, body);
  }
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

  if (cfg.containsKey("temp_min")) g_config.tempMin = cfg["temp_min"].as<float>();
  if (cfg.containsKey("temp_max")) g_config.tempMax = cfg["temp_max"].as<float>();
  if (cfg.containsKey("pressure_min")) g_config.pressureMin = cfg["pressure_min"].as<float>();
  if (cfg.containsKey("pressure_max")) g_config.pressureMax = cfg["pressure_max"].as<float>();
  if (cfg.containsKey("leak_adc_threshold")) g_config.leakAdcThreshold = cfg["leak_adc_threshold"].as<int>();
  if (cfg.containsKey("sample_interval_ms")) g_config.sampleIntervalMs = cfg["sample_interval_ms"].as<uint32_t>();
  if (cfg.containsKey("buzzer_enabled")) g_config.buzzerEnabled = cfg["buzzer_enabled"].as<bool>();
  if (g_config.sampleIntervalMs < 1000) g_config.sampleIntervalMs = 1000;
}

void ensureBackendSession() {
  if (hasFreshToken()) return;
  if (g_deviceUuid.isEmpty()) {
    if (!registerDevice()) return;
  }
  if (!g_claimed || !authenticate()) {
    if (g_deviceUuid.isEmpty()) registerDevice();
    else authenticate();
  }
  if (hasFreshToken()) fetchConfig();
}

// ─── Sensor reading helpers ─────────────────────────────────────────────────
void publishLeakEvent(const char *eventType, float temp, float humidity, float pressure, int adc) {
  if (g_accessToken.isEmpty()) return;
  StaticJsonDocument<512> req;
  req["status"] = "alarm";
  req["message"] = "leak_event";
  req["uuid"] = g_deviceUuid;
  JsonObject data = req.createNestedObject("data");
  data["event_type"] = eventType;
  if (!isnan(temp)) data["temperature"] = temp;
  if (!isnan(humidity)) data["humidity"] = humidity;
  if (!isnan(pressure)) data["pressure"] = pressure;
  data["adc_value"] = adc;
  data["rssi"] = WiFi.RSSI();
  String body; serializeJson(req, body);

  String resp;
  httpSend("POST", String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/leak/event",
           &g_accessToken, body, resp);
}

void publishStatus(float temp, float humidity, float pressure, int adc) {
  if (g_accessToken.isEmpty()) return;
  StaticJsonDocument<512> req;
  req["status"] = "ok";
  req["message"] = "heartbeat";
  req["uuid"] = g_deviceUuid;
  JsonObject data = req.createNestedObject("data");
  if (!isnan(temp)) data["temperature"] = temp;
  if (!isnan(humidity)) data["humidity"] = humidity;
  if (!isnan(pressure)) data["pressure"] = pressure;
  data["adc_value"] = adc;
  data["sensor_kind"] = g_sensorType == SENSOR_BME280 ? "bme280"
                        : g_sensorType == SENSOR_BMP280 ? "bmp280" : "none";
  data["rssi"] = WiFi.RSSI();
  data["uptime_ms"] = millis();
  String body; serializeJson(req, body);

  String resp;
  httpSend("POST", String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/leak/status",
           &g_accessToken, body, resp);
}

// ─── Sensor init ───────────────────────────────────────────────────────────
void initSensor() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(100000);
  delay(50);

  auto readChipId = [](uint8_t addr) -> uint8_t {
    Wire.beginTransmission(addr);
    Wire.write(0xD0);
    if (Wire.endTransmission(false) != 0) return 0xFF;
    Wire.requestFrom(addr, (uint8_t)1);
    return Wire.available() ? Wire.read() : 0xFF;
  };

  for (uint8_t addr : {0x76, 0x77}) {
    uint8_t id = readChipId(addr);
    if (id == 0x60) {
      if (bme.begin(addr)) { g_sensorType = SENSOR_BME280; Serial.printf("[Sensor] BME280 @0x%02X\n", addr); return; }
    } else if (id == 0x56 || id == 0x57 || id == 0x58) {
      if (bmp.begin(addr)) { g_sensorType = SENSOR_BMP280; Serial.printf("[Sensor] BMP280 @0x%02X\n", addr); return; }
    }
  }
  Serial.println("[Sensor] not found — check I2C pull-ups");
}

// ─── Local HTTP server handlers ────────────────────────────────────────────
void handleHttpRoot() {
  if (!g_httpServer.authenticate(kAdminUser, kAdminPass)) {
    g_httpServer.requestAuthentication();
    return;
  }
  String ssid = WiFi.SSID();
  String ip   = WiFi.localIP().toString();
  int    rssi = WiFi.RSSI();
  String uuid = g_deviceUuid.isEmpty() ? "(не зарегистрировано)" : g_deviceUuid;
  String st   = g_claimed ? "claimed" : "unclaimed";
  String tok  = g_accessToken.isEmpty() ? "нет" : "активен";
  String sens = g_sensorType == SENSOR_BME280 ? "BME280"
              : g_sensorType == SENSOR_BMP280 ? "BMP280" : "не найден";

  String html = F(
    "<!DOCTYPE html><html lang='ru'><head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>WaterLeakSensor</title>"
    "<style>"
    "body{font-family:sans-serif;max-width:480px;margin:30px auto;padding:0 16px;background:#f0f2f5}"
    "h1{color:#1a1a1a;font-size:1.4em;margin-bottom:4px}"
    "h2{color:#444;font-size:1em;margin:0 0 12px}"
    ".card{background:#fff;border-radius:10px;padding:16px;margin-bottom:16px;box-shadow:0 1px 6px rgba(0,0,0,.1)}"
    ".row{display:flex;justify-content:space-between;align-items:center;padding:7px 0;border-bottom:1px solid #f0f0f0}"
    ".row:last-child{border-bottom:none}"
    ".lbl{color:#888;font-size:.88em}"
    ".val{font-weight:600;color:#222;font-size:.9em;text-align:right;word-break:break-all;max-width:60%}"
    "button{display:block;width:100%;padding:13px;background:#e53935;color:#fff;border:none;"
    "border-radius:8px;font-size:1em;cursor:pointer;font-weight:600}"
    "button:hover{background:#c62828}"
    ".note{font-size:.8em;color:#999;margin-top:10px;line-height:1.5}"
    "</style></head><body>"
    "<h1>WaterLeakSensor</h1><h2>Панель управления</h2>"
    "<div class='card'>"
  );
  html += "<div class='row'><span class='lbl'>Wi-Fi сеть</span><span class='val'>" + ssid + "</span></div>";
  html += "<div class='row'><span class='lbl'>IP адрес</span><span class='val'>" + ip + "</span></div>";
  html += "<div class='row'><span class='lbl'>Сигнал</span><span class='val'>" + String(rssi) + " dBm</span></div>";
  html += "<div class='row'><span class='lbl'>UUID</span><span class='val'>" + uuid + "</span></div>";
  html += "<div class='row'><span class='lbl'>Статус</span><span class='val'>" + st + "</span></div>";
  html += "<div class='row'><span class='lbl'>Токен</span><span class='val'>" + tok + "</span></div>";
  html += "<div class='row'><span class='lbl'>Датчик</span><span class='val'>" + sens + "</span></div>";
  html += F("</div>"
    "<div class='card'>"
    "<form method='POST' action='/reset-wifi'"
    " onsubmit=\"return confirm('Сбросить Wi-Fi и перезагрузить устройство?')\">"
    "<button type='submit'>Сменить Wi-Fi / сброс</button>"
    "</form>"
    "<p class='note'>После нажатия устройство перезагрузится и поднимет точку доступа "
    "<b>WaterLeak-Setup</b>. Подключитесь к ней и откройте 192.168.4.1 для ввода "
    "новой Wi-Fi сети.</p>"
    "</div>"
    "</body></html>");

  g_httpServer.send(200, "text/html; charset=utf-8", html);
}

void handleHttpResetWifi() {
  if (!g_httpServer.authenticate(kAdminUser, kAdminPass)) {
    g_httpServer.requestAuthentication();
    return;
  }
  g_httpServer.send(200, "text/html; charset=utf-8",
    "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Сброс Wi-Fi</title>"
    "<style>body{font-family:sans-serif;text-align:center;margin-top:60px;background:#f0f2f5}"
    "h2{color:#333}.note{color:#888;font-size:.9em}</style>"
    "</head><body>"
    "<h2>Wi-Fi настройки сброшены.</h2>"
    "<p class='note'>Устройство перезагружается...<br>"
    "Подключитесь к точке доступа <b>WaterLeak-Setup</b></p>"
    "</body></html>");
  delay(500);
  WiFiManager wm;
  wm.resetSettings();
  delay(300);
  ESP.restart();
}

void setupHttpServer() {
  g_httpServer.on("/", HTTP_GET,  handleHttpRoot);
  g_httpServer.on("/reset-wifi", HTTP_POST, handleHttpResetWifi);
  g_httpServer.begin();
  Serial.printf("[HTTP] admin UI at http://%s/  (admin/admin)\n",
                WiFi.localIP().toString().c_str());
}

// ─── Setup ─────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== WaterLeakSensor ===");

  // Check D3 (GPIO0 / FLASH button) before WiFiManager runs.
  // Hold D3 low at power-on to force the config portal and enter new WiFi creds.
  pinMode(0, INPUT_PULLUP);
  delay(50);
  g_forcePortal = (digitalRead(0) == LOW);
  if (g_forcePortal) Serial.println("[WiFi] D3 held — will force config portal");

  pinMode(PIN_BUZZER, OUTPUT);
  noTone(PIN_BUZZER);

  initSensor();
  loadIdentity();

  // ── Wi-Fi via captive portal ────────────────────────────────────────────
  // Первый старт или D3 удерживается → AP "WaterLeak-Setup" (192.168.4.1).
  // Обычный старт → автоподключение к сохранённой сети; если не удаётся за
  // 20 с — тоже поднимается портал (3 мин), потом перезапуск.
  // Смена точки в рантайме: WiFi теряется > 120 с → перезапуск → портал.
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);   // 3 минуты — потом рестарт
  wm.setConnectTimeout(20);
  if (g_forcePortal) {
    Serial.println("[WiFi] resetting saved credentials");
    wm.resetSettings();
  }
  if (wm.autoConnect("WaterLeak-Setup")) {
    Serial.printf("[WiFi] OK  SSID=%s  IP=%s\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    beepWifiConnected();
  } else {
    Serial.println("[WiFi] portal timeout — restarting");
    ESP.restart();
  }

  setupHttpServer();
  ensureBackendSession();
}

// ─── Loop ──────────────────────────────────────────────────────────────────
uint32_t g_lastSample = 0;
uint32_t g_lastStatus = 0;
uint32_t g_lastTempAlarm = 0;
uint32_t g_lastPressureAlarm = 0;
uint32_t g_lastLeakAlarm = 0;
const uint32_t kAlarmCooldownMs = 10000;
const uint32_t kStatusIntervalMs = 30000;

void loop() {
  g_httpServer.handleClient();

  const uint32_t now = millis();

  if (WiFi.status() != WL_CONNECTED) {
    if (g_wifiLostMs == 0) g_wifiLostMs = now;
    if (now - g_wifiLostMs > 120000UL) {
      Serial.println("[WiFi] disconnected 120 s — restarting for new portal");
      ESP.restart();
    }
    delay(500); return;
  }
  g_wifiLostMs = 0;
  if (!hasFreshToken()) ensureBackendSession();

  if (now - g_lastSample < g_config.sampleIntervalMs) return;
  g_lastSample = now;

  float temp = NAN, humidity = NAN, pressure = NAN;
  if (g_sensorType == SENSOR_BME280) {
    temp = bme.readTemperature();
    humidity = bme.readHumidity();
    pressure = bme.readPressure() / 100.0F * 0.7500637554;
  } else if (g_sensorType == SENSOR_BMP280) {
    temp = bmp.readTemperature();
    pressure = bmp.readPressure() / 100.0F * 0.7500637554;
  }

  int adc = analogRead(PIN_LEAK);
  Serial.printf("[sample] T=%.1f H=%.1f P=%.1f ADC=%d\n", temp, humidity, pressure, adc);

  // Temperature thresholds
  if (!isnan(temp) && now - g_lastTempAlarm >= kAlarmCooldownMs) {
    if (temp > g_config.tempMax) {
      g_lastTempAlarm = now; beepTemperatureAlert();
      publishLeakEvent("temp_high", temp, humidity, pressure, adc);
    } else if (temp < g_config.tempMin) {
      g_lastTempAlarm = now; beepTemperatureAlert();
      publishLeakEvent("temp_low", temp, humidity, pressure, adc);
    }
  }

  // Pressure thresholds
  if (!isnan(pressure) && now - g_lastPressureAlarm >= kAlarmCooldownMs) {
    if (pressure > g_config.pressureMax) {
      g_lastPressureAlarm = now; beepTemperatureAlert();
      publishLeakEvent("pressure_high", temp, humidity, pressure, adc);
    } else if (pressure < g_config.pressureMin) {
      g_lastPressureAlarm = now; beepTemperatureAlert();
      publishLeakEvent("pressure_low", temp, humidity, pressure, adc);
    }
  }

  // Leak probe
  if (adc > g_config.leakAdcThreshold && now - g_lastLeakAlarm >= kAlarmCooldownMs) {
    g_lastLeakAlarm = now; beepLeakAlert();
    publishLeakEvent("leak", temp, humidity, pressure, adc);
  }

  if (now - g_lastStatus >= kStatusIntervalMs) {
    g_lastStatus = now;
    publishStatus(temp, humidity, pressure, adc);
  }
}
