# Устройство для отслеживания нарушений среды 
Для чего: для фиксации отклонений и последующей работы с данными на сервере 
#### Составные компоненты
- ESP8266 d1 mini WEMOS
- BME280
- SR602

####  Подключение:
-  SR602  → D5 (GPIO14)
-  BME280 → SDA=D2 (GPIO4), SCL=D1 (GPIO5), VCC=3.3V, GND=GND
#### Библиотеки Arduino
- Adafruit BME280 Library
- Adafruit Unified Sensor
- ArduinoJson 
- NTPClient 

``` 
Прошивка и отладка с помощью Arduino IDE
```
#### TODO:
*НЕОБХОДИМО В ОЧЕРЕДНОЙ РАЗ ПРОВЕРИТЬ SR602 НА ARDUINO UNO И ПОНЯТЬ ПОЧЕМУ НЕ РАБОТАЕТ НА WEMOS*