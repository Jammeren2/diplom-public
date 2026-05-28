#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_Sensor.h>

// ─── Пины ────────────────────────────────────────────────────────────────────
// D3=GPIO0 — boot mode pin, НЕ использовать для нагрузок к GND!
#define PIN_BUZZER   D6   // пищалка на D6
#define PIN_LEAK     A0   // датчик протечки HW-038
#define I2C_SCL      D1   // GPIO5
#define I2C_SDA      D2   // GPIO4

// ─── WiFi ─────────────────────────────────────────────────────────────────────
const char* WIFI_SSID = "Keenetic-8558";
const char* WIFI_PASS = "WFJvNvD5";

// ─── Пороги ───────────────────────────────────────────────────────────────────
const float TEMP_MIN    = 18.0;   // °C
const float TEMP_MAX    = 30.0;   // °C
const int   LEAK_THRESH = 100;    // ADC > 100 → вода (HW-038: сухой ≈ 7, мокрый ≈ 300-500)

// ─── Интервалы (мс) ───────────────────────────────────────────────────────────
const unsigned long SENSOR_INTERVAL = 5000;
const unsigned long ALARM_INTERVAL  = 10000;

// ─── Объекты сенсоров ─────────────────────────────────────────────────────────
Adafruit_BME280 bme;
Adafruit_BMP280 bmp;
enum SensorType { SENSOR_NONE, SENSOR_BME280, SENSOR_BMP280 };
SensorType sensorType = SENSOR_NONE;

// ─── Мелодии пищалки ──────────────────────────────────────────────────────────

// WiFi подключён: два восходящих писка
void beepWifiConnected() {
    tone(PIN_BUZZER, 880,  120); delay(160);
    tone(PIN_BUZZER, 1320, 180); delay(220);
    noTone(PIN_BUZZER);
}

// Температура вне диапазона: три резких писка
void beepTemperatureAlert() {
    for (int i = 0; i < 3; i++) {
        tone(PIN_BUZZER, 2000, 100); delay(150);
    }
    noTone(PIN_BUZZER);
}

// Протечка: SOS (...---...)
void beepLeakAlert() {
    const int dot = 80, dash = 240, gap = 100, letter = 300;
    auto dot_  = [&]{ tone(PIN_BUZZER, 2500, dot);  delay(dot  + gap); };
    auto dash_ = [&]{ tone(PIN_BUZZER, 2500, dash); delay(dash + gap); };
    dot_(); dot_(); dot_();           delay(letter);
    dash_(); dash_(); dash_();        delay(letter);
    dot_(); dot_(); dot_();
    noTone(PIN_BUZZER);
}

unsigned long lastTempAlarm = 0;
unsigned long lastLeakAlarm = 0;

// ─── Инициализация сенсора ────────────────────────────────────────────────────
void initSensor() {
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(100000);
    delay(50);

    // Читаем chip_id из регистра 0xD0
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
            Serial.printf("[Sensor] BME280 @ 0x%02X (temp+hum+press)\n", addr);
            if (bme.begin(addr)) { sensorType = SENSOR_BME280; return; }
        } else if (id == 0x56 || id == 0x57 || id == 0x58) {
            Serial.printf("[Sensor] BMP280 @ 0x%02X (temp+press, no humidity)\n", addr);
            if (bmp.begin(addr)) { sensorType = SENSOR_BMP280; return; }
        }
    }
    Serial.println("[Sensor] NOT FOUND — проверь pull-ups 4.7k на D1 и D2");
}

// ─── Setup ────────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n\n=== ESP8266 Monitor ===");

    pinMode(PIN_BUZZER, OUTPUT);
    noTone(PIN_BUZZER);

    initSensor();

    // WiFi
    Serial.printf("[WiFi] Подключаюсь к %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    int att = 0;
    while (WiFi.status() != WL_CONNECTED && att < 40) {
        delay(500); Serial.print("."); att++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\n[WiFi] OK! IP: %s\n", WiFi.localIP().toString().c_str());
        beepWifiConnected();  // ←── два писка при подключении
    } else {
        Serial.println("\n[WiFi] Нет подключения");
    }
}

// ─── Loop ─────────────────────────────────────────────────────────────────────
unsigned long lastSensorRead = 0;

void loop() {
    unsigned long now = millis();
    if (now - lastSensorRead < SENSOR_INTERVAL) return;
    lastSensorRead = now;

    // ── Температура и давление ────────────────────────────────────────────────
    float temp = NAN, humidity = NAN, pressure = NAN;

    if (sensorType == SENSOR_BME280) {
        temp     = bme.readTemperature();
        humidity = bme.readHumidity();
        pressure = bme.readPressure() / 100.0F;
        Serial.printf("[BME280] %.1f°C  влаж: %.1f%%  %.1f hPa\n",
                      temp, humidity, pressure);
    } else if (sensorType == SENSOR_BMP280) {
        temp     = bmp.readTemperature();
        pressure = bmp.readPressure() / 100.0F *  0.7500637554F;
        Serial.printf("[BMP280] %.1f°C  %.1fмм ртутного столба\n",
                      temp, pressure);
    } else {
        Serial.println("[Sensor] не найден");
    }

    // Тревога по температуре
    if (!isnan(temp) && (temp < TEMP_MIN || temp > TEMP_MAX)) {
        Serial.printf("[!] ТЕМП %.1f°C вне [%.0f..%.0f]\n", temp, TEMP_MIN, TEMP_MAX);
        if (now - lastTempAlarm >= ALARM_INTERVAL) {
            lastTempAlarm = now;
            beepTemperatureAlert();  // ←── три резких писка
        }
    }

    // ── Датчик протечки ───────────────────────────────────────────────────────
    int leak = analogRead(PIN_LEAK);
    bool wet = (leak > LEAK_THRESH);  // мокро = высокий ADC
    Serial.printf("[HW-038] ADC: %d  %s\n", leak, wet ? "*** ВОДА! ***" : "сухо");

    if (wet && now - lastLeakAlarm >= ALARM_INTERVAL) {
        lastLeakAlarm = now;
        beepLeakAlert();  // ←── SOS писк
    }
}
