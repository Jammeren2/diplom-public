// MotionCamera (CamLenghDevice) — production firmware
// ESP32-CAM (AI-Thinker, OV2640) + HY-SRF05 ultrasonic distance sensor.
//
// Behaviour:
//   * На первом включении поднимается точка доступа "MotionCam-Setup".
//     Подключитесь к ней, откройте браузер (192.168.4.1), введите SSID и
//     пароль своей сети — камера сохранит их в NVS и больше не будет
//     поднимать портал при последующих перезагрузках.
//     Чтобы сбросить Wi-Fi настройки — удерживайте кнопку IO0 при старте
//     или нажмите кнопку на странице настроек (http://<IP>/).
//   * В штатном режиме по адресу http://<IP>/ доступен веб-интерфейс
//     (логин admin / пароль admin) со статусом устройства и кнопкой
//     смены Wi-Fi без физического доступа к устройству.
//   * The device registers, waits to be claimed from the dashboard, authenticates
//     and pulls its configuration (distance sensitivity, measure interval, JPEG
//     quality, flash enable).
//   * It measures distance continuously. When the distance deviates from the
//     rolling baseline by more than `distance_sensitivity_cm`, it turns the
//     on-board flash LED (GPIO4) to maximum, captures a high-quality frame,
//     stores it on the microSD card (or keeps it only in RAM if no card is
//     present), and uploads it to the server together with the distance data.
//   * It also opens a WebSocket to the backend. When a linked alarm sensor
//     (impact / leak) fires, the server pushes a `capture` command and the
//     camera takes a flash photo on demand (trigger = "alarm").
//
// SD vs. ultrasonic pin note:
//   The on-board SD slot uses GPIO14 (CLK) and GPIO15 (CMD) on the SD_MMC bus,
//   so the HY-SRF05 CANNOT share IO14/IO15 as the README table suggests. We run
//   SD_MMC in 1-bit mode (CLK=14, CMD=15, DATA0=2) which frees GPIO4/12/13, and
//   wire the sensor to the test-firmware pins TRIG=13 / ECHO=12. GPIO4 is the
//   flash LED. Keep the R1/R2 divider on ECHO (5V -> 3.3V).

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WiFiManager.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <esp_camera.h>
#include <FS.h>
#include <SD_MMC.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// ─── Pins ──────────────────────────────────────────────────────────────────
#define TRIG_PIN  13
#define ECHO_PIN  12
#define FLASH_PIN 4

// AI-Thinker ESP32-CAM camera pin map
#define PWDN_GPIO_NUM   32
#define RESET_GPIO_NUM  -1
#define XCLK_GPIO_NUM    0
#define SIOD_GPIO_NUM   26
#define SIOC_GPIO_NUM   27
#define Y9_GPIO_NUM     35
#define Y8_GPIO_NUM     34
#define Y7_GPIO_NUM     39
#define Y6_GPIO_NUM     36
#define Y5_GPIO_NUM     21
#define Y4_GPIO_NUM     19
#define Y3_GPIO_NUM     18
#define Y2_GPIO_NUM      5
#define VSYNC_GPIO_NUM  25
#define HREF_GPIO_NUM   23
#define PCLK_GPIO_NUM   22

// ─── Local HTTP admin server ────────────────────────────────────────────────
static const char *kAdminUser = "admin";
static const char *kAdminPass = "admin";
WebServer g_httpServer(80);

// ─── Backend ───────────────────────────────────────────────────────────────
static const char *kApiHost = "diplom.example.com";
static const uint16_t kApiPort = 443;
static const char *kApiBaseUrl = "https://diplom.example.com/api/v1";
static const char *kDeviceType = "MotionCamera";
static const uint16_t kHttpTimeoutMs = 15000;
static const char *kPhotoDir = "/photos";
static const int kMaxSdPhotos = 50;

// ─── Runtime configuration ─────────────────────────────────────────────────
struct MotionConfig {
  float distanceSensitivityCm = 15.0f;
  uint32_t measureIntervalMs = 500;
  int jpegQuality = 10;       // lower = higher quality (esp_camera scale 0..63)
  bool ledFlashEnabled = true;
};
MotionConfig g_config;

// ─── Persisted identity ────────────────────────────────────────────────────
Preferences g_prefs;
String g_deviceUuid;
String g_hardwareHash;
String g_accessToken;
uint32_t g_tokenIssuedAtMs = 0;
uint32_t g_tokenTtlSec = 0;
bool g_claimed = false;

// ─── State ─────────────────────────────────────────────────────────────────
bool g_sdReady = false;
float g_baselineCm = NAN;
WebSocketsClient g_ws;
volatile bool g_alarmCaptureRequested = false;
bool g_forcePortal = false;
uint32_t g_wifiLostMs = 0;

// ─── Identity / hashing helpers ────────────────────────────────────────────
String deviceStableId() {
  const uint64_t mac = ESP.getEfuseMac();
  char buf[13];
  snprintf(buf, sizeof(buf), "%04lX%08lX",
           static_cast<unsigned long>((mac >> 32) & 0xFFFFULL),
           static_cast<unsigned long>(mac & 0xFFFFFFFFULL));
  return String(buf);
}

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

// ─── Persistence (NVS) ─────────────────────────────────────────────────────
void loadIdentity() {
  g_prefs.begin("motioncam", true);
  g_deviceUuid = g_prefs.getString("uuid", "");
  g_hardwareHash = g_prefs.getString("hw_hash", "");
  g_claimed = g_prefs.getBool("claimed", false);
  g_prefs.end();
}

void saveIdentity() {
  g_prefs.begin("motioncam", false);
  g_prefs.putString("uuid", g_deviceUuid);
  g_prefs.putString("hw_hash", g_hardwareHash);
  g_prefs.putBool("claimed", g_claimed);
  g_prefs.end();
}

// ─── HTTP helper (JSON) ────────────────────────────────────────────────────
int httpSendJson(const char *method, const String &url, const String *token,
                 const String &body, String &response) {
  response = "";
  if (WiFi.status() != WL_CONNECTED) return -1;

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  if (!http.begin(client, url)) return -2;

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
  req["hardware_identity"] = String("esp32cam:") + deviceStableId();
  String body; serializeJson(req, body);

  String resp;
  int status = httpSendJson("POST", String(kApiBaseUrl) + "/devices/register", nullptr, body, resp);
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
  int status = httpSendJson("POST", String(kApiBaseUrl) + "/devices/auth", nullptr, body, resp);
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
  int status = httpSendJson("GET", String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/config",
                            &g_accessToken, "", resp);
  if (status == 401) { g_accessToken = ""; return; }
  if (status < 200 || status >= 300) return;

  StaticJsonDocument<1024> doc;
  if (deserializeJson(doc, resp)) return;
  JsonObjectConst cfg = doc["data"]["configuration"];
  if (cfg.isNull()) return;
  if (cfg.containsKey("distance_sensitivity_cm")) g_config.distanceSensitivityCm = cfg["distance_sensitivity_cm"].as<float>();
  if (cfg.containsKey("measure_interval_ms")) g_config.measureIntervalMs = cfg["measure_interval_ms"].as<uint32_t>();
  if (cfg.containsKey("jpeg_quality")) g_config.jpegQuality = cfg["jpeg_quality"].as<int>();
  if (cfg.containsKey("led_flash_enabled")) g_config.ledFlashEnabled = cfg["led_flash_enabled"].as<bool>();
  if (g_config.measureIntervalMs < 100) g_config.measureIntervalMs = 100;

  sensor_t *s = esp_camera_sensor_get();
  if (s) s->set_quality(s, constrain(g_config.jpegQuality, 4, 63));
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

// ─── Distance ──────────────────────────────────────────────────────────────
float measureDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long duration = pulseIn(ECHO_PIN, HIGH, 30000UL);  // 30 ms timeout (~5 m)
  if (duration == 0) return NAN;
  return duration * 0.0343f / 2.0f;
}

void publishDistance(float distance, float deviation) {
  if (g_accessToken.isEmpty()) return;
  StaticJsonDocument<384> req;
  req["status"] = "ok";
  req["message"] = "distance";
  req["uuid"] = g_deviceUuid;
  JsonObject data = req.createNestedObject("data");
  if (!isnan(distance)) data["distance_cm"] = distance;
  if (!isnan(g_baselineCm)) data["baseline_cm"] = g_baselineCm;
  if (!isnan(deviation)) data["deviation_cm"] = deviation;
  data["rssi"] = WiFi.RSSI();
  String body; serializeJson(req, body);
  String resp;
  httpSendJson("POST", String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/motion/distance",
               &g_accessToken, body, resp);
}

// ─── SD storage ────────────────────────────────────────────────────────────
String saveToSd(const uint8_t *buf, size_t len) {
  if (!g_sdReady) return "";
  if (!SD_MMC.exists(kPhotoDir)) SD_MMC.mkdir(kPhotoDir);
  String path = String(kPhotoDir) + "/IMG_" + String(millis()) + ".jpg";
  File f = SD_MMC.open(path, FILE_WRITE);
  if (!f) return "";
  f.write(buf, len);
  f.close();
  return path;
}

// After saving, if there are >= kMaxSdPhotos files, delete everything except the
// newest (the file we just wrote), as required by the rotation rule.
void enforceSdRotation(const String &keepPath) {
  if (!g_sdReady) return;
  File dir = SD_MMC.open(kPhotoDir);
  if (!dir || !dir.isDirectory()) return;

  int count = 0;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) { count++; e.close(); }
  dir.close();
  if (count < kMaxSdPhotos) return;

  dir = SD_MMC.open(kPhotoDir);
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    String name = String(kPhotoDir) + "/" + String(e.name()).substring(String(e.name()).lastIndexOf('/') + 1);
    String full = e.path();  // absolute path
    e.close();
    if (full != keepPath) SD_MMC.remove(full);
  }
  dir.close();
  Serial.println("[SD] rotation: kept only the newest photo");
}

// ─── Multipart photo upload ────────────────────────────────────────────────
bool uploadPhoto(const uint8_t *jpeg, size_t jpegLen, float distance, float baseline,
                 const char *trigger, bool storedOnSd) {
  if (g_accessToken.isEmpty()) return false;

  const String boundary = "----motioncam" + String(millis(), HEX);
  auto field = [&](const String &name, const String &value) {
    return "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
  };

  String head;
  if (!isnan(distance)) head += field("distance_cm", String(distance, 2));
  if (!isnan(baseline)) head += field("baseline_cm", String(baseline, 2));
  head += field("trigger", trigger);
  head += field("stored_on_sd", storedOnSd ? "true" : "false");
  head += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"image\"; filename=\"photo.jpg\"\r\n";
  head += "Content-Type: image/jpeg\r\n\r\n";
  const String tail = "\r\n--" + boundary + "--\r\n";

  const size_t total = head.length() + jpegLen + tail.length();
  uint8_t *body = (uint8_t *)heap_caps_malloc(total, MALLOC_CAP_SPIRAM);
  if (!body) body = (uint8_t *)malloc(total);
  if (!body) { Serial.println("[upload] OOM"); return false; }

  size_t off = 0;
  memcpy(body + off, head.c_str(), head.length()); off += head.length();
  memcpy(body + off, jpeg, jpegLen); off += jpegLen;
  memcpy(body + off, tail.c_str(), tail.length()); off += tail.length();

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setConnectTimeout(kHttpTimeoutMs);
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);

  const String url = String(kApiBaseUrl) + "/devices/" + g_deviceUuid + "/motion/photo";
  bool ok = false;
  if (http.begin(client, url)) {
    http.addHeader("Content-Type", "multipart/form-data; boundary=" + boundary);
    http.addHeader("Authorization", String("Bearer ") + g_accessToken);
    int status = http.POST(body, total);
    Serial.printf("[upload] HTTP %d (%u bytes)\n", status, (unsigned)total);
    ok = (status >= 200 && status < 300);
    if (status == 401) g_accessToken = "";
    http.end();
  }
  free(body);
  return ok;
}

// ─── Capture pipeline ──────────────────────────────────────────────────────
void captureAndUpload(const char *trigger, float distance) {
  const bool flash = g_config.ledFlashEnabled;
  if (flash) { digitalWrite(FLASH_PIN, HIGH); delay(120); }  // flash at full power

  camera_fb_t *fb = esp_camera_fb_get();
  if (flash) digitalWrite(FLASH_PIN, LOW);
  if (!fb) { Serial.println("[cam] capture failed"); return; }

  String sdPath = saveToSd(fb->buf, fb->len);
  const bool storedOnSd = !sdPath.isEmpty();

  bool uploaded = uploadPhoto(fb->buf, fb->len, distance, g_baselineCm, trigger, storedOnSd);
  esp_camera_fb_return(fb);

  if (storedOnSd) {
    // Keep at most kMaxSdPhotos; drop the old ones once the cap is reached.
    enforceSdRotation(sdPath);
  } else if (uploaded) {
    // No SD card: nothing persisted locally, the frame buffer is already freed.
    Serial.println("[cam] no SD — frame kept only until upload");
  }
}

// ─── WebSocket (alarm-driven capture) ──────────────────────────────────────
void onWsEvent(WStype_t type, uint8_t *payload, size_t length) {
  if (type == WStype_CONNECTED) {
    Serial.println("[ws] connected");
  } else if (type == WStype_DISCONNECTED) {
    Serial.println("[ws] disconnected");
  } else if (type == WStype_TEXT) {
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, payload, length)) return;
    const char *t = doc["type"] | "";
    if (strcmp(t, "capture") == 0) {
      Serial.println("[ws] alarm capture requested");
      g_alarmCaptureRequested = true;
    }
  }
}

void connectWebSocket() {
  if (g_deviceUuid.isEmpty() || g_accessToken.isEmpty()) return;
  const String path = String("/api/v1/ws/devices/") + g_deviceUuid + "?token=" + g_accessToken;
  g_ws.beginSSL(kApiHost, kApiPort, path.c_str());
  g_ws.onEvent(onWsEvent);
  g_ws.setReconnectInterval(5000);
}

// ─── Camera init ───────────────────────────────────────────────────────────
bool initCamera() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_LATEST;
  config.fb_location = CAMERA_FB_IN_PSRAM;

  if (psramFound()) {
    config.frame_size = FRAMESIZE_UXGA;   // high quality
    config.jpeg_quality = g_config.jpegQuality;
    config.fb_count = 2;
  } else {
    config.frame_size = FRAMESIZE_SVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) { Serial.printf("[cam] init failed 0x%x\n", err); return false; }
  return true;
}

void calibrateBaseline() {
  float sum = 0; int n = 0;
  for (int i = 0; i < 10; i++) {
    float d = measureDistanceCm();
    if (!isnan(d)) { sum += d; n++; }
    delay(60);
  }
  g_baselineCm = n > 0 ? sum / n : NAN;
  Serial.printf("[dist] baseline = %.1f cm\n", g_baselineCm);
}

// ─── Local HTTP server handlers ────────────────────────────────────────────
void handleHttpRoot() {
  if (!g_httpServer.authenticate(kAdminUser, kAdminPass)) {
    g_httpServer.requestAuthentication();
    return;
  }
  String ssid  = WiFi.SSID();
  String ip    = WiFi.localIP().toString();
  int    rssi  = WiFi.RSSI();
  String uuid  = g_deviceUuid.isEmpty() ? "(не зарегистрировано)" : g_deviceUuid;
  String st    = g_claimed ? "claimed" : "unclaimed";
  String tok   = g_accessToken.isEmpty() ? "нет" : "активен";

  String html = F(
    "<!DOCTYPE html><html lang='ru'><head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>MotionCamera</title>"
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
    "<h1>MotionCamera</h1><h2>Панель управления</h2>"
    "<div class='card'>"
  );
  html += "<div class='row'><span class='lbl'>Wi-Fi сеть</span><span class='val'>" + ssid + "</span></div>";
  html += "<div class='row'><span class='lbl'>IP адрес</span><span class='val'>" + ip + "</span></div>";
  html += "<div class='row'><span class='lbl'>Сигнал</span><span class='val'>" + String(rssi) + " dBm</span></div>";
  html += "<div class='row'><span class='lbl'>UUID</span><span class='val'>" + uuid + "</span></div>";
  html += "<div class='row'><span class='lbl'>Статус</span><span class='val'>" + st + "</span></div>";
  html += "<div class='row'><span class='lbl'>Токен</span><span class='val'>" + tok + "</span></div>";
  html += F("</div>"
    "<div class='card'>"
    "<form method='POST' action='/reset-wifi'"
    " onsubmit=\"return confirm('Сбросить Wi-Fi и перезагрузить устройство?')\">"
    "<button type='submit'>Сменить Wi-Fi / сброс</button>"
    "</form>"
    "<p class='note'>После нажатия устройство перезагрузится и поднимет точку доступа "
    "<b>MotionCam-Setup</b>. Подключитесь к ней и откройте 192.168.4.1 для ввода "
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
    "Подключитесь к точке доступа <b>MotionCam-Setup</b></p>"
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

// ─── Setup / loop ──────────────────────────────────────────────────────────
void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);  // disable brownout for camera bursts
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== MotionCamera ===");

  // Check IO0 (GPIO0 / BOOT button) before camera claims the pin as XCLK.
  // Hold IO0 low at power-on to force the config portal and enter new WiFi creds.
  pinMode(0, INPUT_PULLUP);
  delay(50);
  g_forcePortal = (digitalRead(0) == LOW);
  if (g_forcePortal) Serial.println("[WiFi] IO0 held — will force config portal");

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(FLASH_PIN, OUTPUT);
  digitalWrite(FLASH_PIN, LOW);

  if (!initCamera()) Serial.println("[cam] continuing without camera");

  // SD in 1-bit mode keeps GPIO4/12/13 free for flash + ultrasonic.
  if (SD_MMC.begin("/sdcard", true)) {
    g_sdReady = SD_MMC.cardType() != CARD_NONE;
    Serial.printf("[SD] %s\n", g_sdReady ? "ready (1-bit)" : "no card");
  } else {
    Serial.println("[SD] init failed — storing in RAM only");
  }

  loadIdentity();

  // ── Wi-Fi via captive portal ────────────────────────────────────────────
  // Первый старт или IO0 удерживается → AP "MotionCam-Setup" (192.168.4.1).
  // Обычный старт → автоподключение к сохранённой сети; если не удаётся за
  // 20 с — тоже поднимается портал (3 мин), потом перезапуск.
  // Смена точки в рантайме: WiFi теряется > 120 с → перезапуск → портал.
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);   // 3 минуты — потом рестарт
  wm.setConnectTimeout(20);
  if (g_forcePortal) {
    Serial.println("[WiFi] resetting saved credentials");
    wm.resetSettings();
  }
  if (wm.autoConnect("MotionCam-Setup")) {
    Serial.printf("[WiFi] OK  SSID=%s  IP=%s\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  } else {
    Serial.println("[WiFi] portal timeout — restarting");
    ESP.restart();
  }

  setupHttpServer();
  ensureBackendSession();
  calibrateBaseline();
  connectWebSocket();
}

uint32_t g_lastMeasure = 0;
uint32_t g_lastHeartbeat = 0;
const uint32_t kHeartbeatMs = 30000;

void loop() {
  g_httpServer.handleClient();
  g_ws.loop();

  if (WiFi.status() != WL_CONNECTED) {
    if (g_wifiLostMs == 0) g_wifiLostMs = millis();
    if (millis() - g_wifiLostMs > 120000UL) {
      Serial.println("[WiFi] disconnected 120 s — restarting for new portal");
      ESP.restart();
    }
    delay(500); return;
  }
  g_wifiLostMs = 0;
  if (!hasFreshToken()) { ensureBackendSession(); connectWebSocket(); }

  if (g_alarmCaptureRequested) {
    g_alarmCaptureRequested = false;
    captureAndUpload("alarm", measureDistanceCm());
  }

  const uint32_t now = millis();
  if (now - g_lastMeasure < g_config.measureIntervalMs) return;
  g_lastMeasure = now;

  float distance = measureDistanceCm();
  if (isnan(distance)) return;
  if (isnan(g_baselineCm)) { g_baselineCm = distance; return; }

  float deviation = fabs(distance - g_baselineCm);
  Serial.printf("[dist] %.1f cm (base %.1f, dev %.1f)\n", distance, g_baselineCm, deviation);

  if (deviation > g_config.distanceSensitivityCm) {
    captureAndUpload("motion", distance);
    g_baselineCm = distance;  // re-baseline to the new position
  }

  if (now - g_lastHeartbeat >= kHeartbeatMs) {
    g_lastHeartbeat = now;
    publishDistance(distance, deviation);
  }
}
