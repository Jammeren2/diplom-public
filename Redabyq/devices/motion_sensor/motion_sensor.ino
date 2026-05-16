//!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
//ТЕСТОВАЯ ВЕРСИЯ НЕ ДЛЯ ПРОДАКШЕНА
//!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
#include <Arduino.h>
#include <Wire.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <WiFiUdp.h>
#include <NTPClient.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <ArduinoJson.h>
#include "config.h"

// ─── Пины ────────────────────────────────────────────────────
#define PIN_SR602   D5        // GPIO14 — выход датчика SR602

// ─── Объекты ─────────────────────────────────────────────────
Adafruit_BME280 bme;

WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, NTP_SERVER, NTP_OFFSET_SEC, 60000);

// ─── Состояние ───────────────────────────────────────────────
volatile bool motionDetected = false;
unsigned long lastSendTime   = 0;

// ─── ISR — прерывание по движению ────────────────────────────
ICACHE_RAM_ATTR void onMotion() {
  motionDetected = true;
}

// ─── Вспомогательные функции ─────────────────────────────────

void connectWiFi() {
  Serial.printf("\n[WiFi] Подключение к: %s", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  uint8_t attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\n[WiFi] Подключено! IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("\n[WiFi] Ошибка подключения! Перезагрузка...");
    delay(3000);
    ESP.restart();
  }
}

/**
 * Возвращает строку ISO-8601: "2025-04-10T14:35:22"
 * Использует время NTP + смещение из конфига.
 */
String getISOTimestamp() {
  timeClient.update();
  time_t rawTime = timeClient.getEpochTime();
  struct tm *ti = localtime(&rawTime);

  char buf[25];
  snprintf(buf, sizeof(buf),
    "%04d-%02d-%02dT%02d:%02d:%02d",
    ti->tm_year + 1900,
    ti->tm_mon  + 1,
    ti->tm_mday,
    ti->tm_hour,
    ti->tm_min,
    ti->tm_sec);
  return String(buf);
}

/**
 * Читает данные с BME280.
 * Возвращает false, если датчик недоступен.
 */
bool readBME(float &temp, float &hum, float &pres) {
  temp = bme.readTemperature();
  hum  = bme.readHumidity();
  pres = bme.readPressure() / 100.0F;   // гПа

  if (isnan(temp) || isnan(hum) || isnan(pres)) {
    Serial.println("[BME280] Ошибка чтения данных!");
    return false;
  }
  return true;
}

/**
 * Отправляет POST-запрос на API.
 * Тело: JSON с датой/временем, температурой, давлением, влажностью.
 */
void sendToAPI(const String &timestamp, float temp, float hum, float pres) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[HTTP] WiFi отсутствует, пропуск отправки.");
    connectWiFi();
    return;
  }

  // Сборка JSON
  StaticJsonDocument<256> doc;
  doc["timestamp"]   = timestamp;
  doc["temperature"] = serialized(String(temp, 2));
  doc["humidity"]    = serialized(String(hum, 2));
  doc["pressure"]    = serialized(String(pres, 2));
  doc["device_id"]   = DEVICE_ID;

  String payload;
  serializeJson(doc, payload);

  Serial.printf("[HTTP] POST → %s%s\n", API_HOST, API_ENDPOINT);
  Serial.printf("[HTTP] Payload: %s\n", payload.c_str());

  std::unique_ptr<BearSSL::WiFiClientSecure> client(new BearSSL::WiFiClientSecure());

  // ⚠ Для продакшена замените на проверку сертификата:
  //   client->setFingerprint(FINGERPRINT);
  //   или client->setCACert(CA_CERT);
  client->setInsecure();   // отключить проверку TLS (только для отладки!)

  HTTPClient http;
  String url = String(API_HOST) + String(API_ENDPOINT);
  http.begin(*client, url);
  http.addHeader("Content-Type", "application/json");

  // Опциональный Bearer-токен
  if (strlen(API_TOKEN) > 0) {
    http.addHeader("Authorization", String("Bearer ") + API_TOKEN);
  }

  int code = http.POST(payload);

  if (code > 0) {
    Serial.printf("[HTTP] Ответ: %d\n", code);
    if (code == HTTP_CODE_OK || code == HTTP_CODE_CREATED) {
      Serial.printf("[HTTP] Тело: %s\n", http.getString().c_str());
    }
  } else {
    Serial.printf("[HTTP] Ошибка: %s\n", http.errorToString(code).c_str());
  }

  http.end();
}

// ─── Setup ───────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n\n=== ESP8266 Motion + BME280 ===");

  // SR602
  pinMode(PIN_SR602, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_SR602), onMotion, RISING);
  Serial.println("[SR602] Инициализирован на D5");

  // BME280
  // Wire.begin(D2, D1);   // SDA, SCL
  // if (!bme.begin(BME280_ADDRESS)) {
  //   Serial.println("[BME280] Датчик не найден! Проверьте подключение.");
  //   while (true) {
  //     delay(1000);
  //   }
  // }
  // // Режим погодной станции — низкое потребление, одиночный замер
  // bme.setSampling(
  //   Adafruit_BME280::MODE_NORMAL,
  //   Adafruit_BME280::SAMPLING_X1,   // температура
  //   Adafruit_BME280::SAMPLING_X1,   // давление
  //   Adafruit_BME280::SAMPLING_X1,   // влажность
  //   Adafruit_BME280::FILTER_OFF,
  //   Adafruit_BME280::STANDBY_MS_1000
  // );
  Serial.println("[BME280] Инициализирован");

  // WiFi
  connectWiFi();

  // NTP
  timeClient.begin();
  timeClient.update();
  Serial.printf("[NTP] Время: %s\n", getISOTimestamp().c_str());

  Serial.println("[READY] Ожидание движения...\n");
}

// ─── Loop ────────────────────────────────────────────────────
void loop() {
  // Переподключение WiFi при разрыве
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WiFi] Соединение потеряно, переподключение...");
    connectWiFi();
  }

  if (motionDetected) {
    motionDetected = false;

    unsigned long now = millis();

    // Антидребезг: не чаще раза в DEBOUNCE_MS миллисекунд
    if (now - lastSendTime < DEBOUNCE_MS) {
      Serial.printf("[SR602] Повтор проигнорирован (кулдаун %lu мс)\n",
                    DEBOUNCE_MS - (now - lastSendTime));
      return;
    }
    lastSendTime = now;

    Serial.println("[SR602] Движение обнаружено!");

    float temp, hum, pres;
    if (readBME(temp, hum, pres)) {
      Serial.printf("[BME280] Температура: %.2f°C | Влажность: %.2f%% | Давление: %.2f гПа\n",
                    temp, hum, pres);

      String ts = getISOTimestamp();
      sendToAPI(ts, temp, hum, pres);
    }
  }

  // Периодическое обновление NTP (раз в 60 секунд, внутри NTPClient)
  timeClient.update();

  delay(50);
}
