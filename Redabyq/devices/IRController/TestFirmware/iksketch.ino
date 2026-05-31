#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <ArduinoJson.h>
#include <WiFiClientSecure.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <ir_Electra.h>  
#include "ESP8266WebServer.h"
const char* ssid = "******";
const char* password = "******";

const uint16_t SEND_PIN = D2;  // D1
IRsend irsend(SEND_PIN);
IRElectraAc ac(SEND_PIN);
WiFiClientSecure secured_client;
ESP8266WebServer server(80);

unsigned long lastTime = 0;
const unsigned long interval = 1000;

void OnFunc() {            //Обработчик для корневого пути
  if (server.method()==HTTP_POST){
      DynamicJsonDocument doc(512);
  
      ac.setPower(true); ac.send();
      doc["powered"] = true;

      Serial.print(F("Stream..."));
      String buf;
      serializeJson(doc, buf);

      server.send(201, F("application/json"), buf);
      Serial.print(F("done."));
  }
}
void OffFunc() {            //Обработчик для корневого пути
  if (server.method()==HTTP_POST){
      DynamicJsonDocument doc(512);
      
      ac.setPower(false); ac.send();
      doc["powered"] = false;

      Serial.print(F("Stream..."));
      String buf;
      serializeJson(doc, buf);

      server.send(201, F("application/json"), buf);
      Serial.print(F("done."));
  }
}



void ChangeTFunc() {  
   int tempint;  bool isValid = true;     //Обработчик для корневого пути
  if (server.method()==HTTP_POST){
    String postBody = server.arg("temp");
    for (int i = 0; i < postBody.length(); i++) {
        if (!isdigit(postBody[i]) && !(i == 0 && postBody[i] == '-')) {
            isValid = false;
            break;
        }
    }
    if (isValid && postBody.length() > 0 && postBody.toInt()>15 && postBody.toInt()<31) {tempint = postBody.toInt();
    Serial.println(postBody);   
      DynamicJsonDocument doc(512);
      
      ac.setTemp(tempint);
      doc["changed"] = true;

      Serial.print(F("Stream..."));
      String buf;
      serializeJson(doc, buf);

      server.send(201, F("application/json"), buf);
      Serial.print(F("done."));
      return;    } else {
        server.send(400, F("application/json"), "BadRequest");
        return;
    }
  }
  server.send(200, "text/plain", "Greetings from the site arduino-tex.ru");
  return;
}
void setCoolSilent18() {
  ac.setPower(true);
  ac.setTemp(18);
  ac.setMode(kElectraAcCool);
  ac.setFan(kElectraAcFanLow);
  // ac.setQuiet(true);
  ac.setSwingV(false);
  ac.setSwingH(false);
}


void setup() {
  server.begin();
  Serial.begin(115200);
  irsend.begin();
  ac.begin();
  setCoolSilent18();
  Serial.println();
  Serial.println();
  Serial.print(F("Старт..."));

  // WiFi.begin(ssid, password);
  // Serial.print("Подключение к Wi-Fi");
  // while (WiFi.status() != WL_CONNECTED) {
  //   delay(500); Serial.print(".");
  // }
  // Serial.println("Wi-Fi подключен: " + WiFi.localIP().toString());

  // server.on("/on", OnFunc);
  // server.on("/off", OffFunc); 
  // server.on("/changetemp", ChangeTFunc);    //Свяжем функцию обработчика с путем
  // server.begin();                    //Запускаем сервер
  // Serial.println("Server listening");

}


void loop() {

  server.handleClient();
  // Обработка команд из Serial
  if (Serial.available() > 0) {
    String command = Serial.readStringUntil('\n');
    command.trim();
    command.toUpperCase();
    
    if (command == "SEND") {
    Serial.print(F("ПОПЫтка"));
    ac.setPower(true); ac.send();
    // } else if (command == "INFO") {
    //   ac.setMode(kElectraAcCool); ac.send();
    // } else if (command == "SAM") {
    //   ac.setPower(false); ac.send();
    // } else {
    //   Serial.println("Неизвестная команда. Используйте SEND или INFO");
    // }
  }}
}
// void setup() {

  
//   digitalWrite(D5, HIGH);
// }

// void loop() {  digitalWrite(D5, HIGH);}