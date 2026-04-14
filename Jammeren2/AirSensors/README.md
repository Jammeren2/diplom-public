# AirSensors

Second PlatformIO project for an ESP32-C3 based air quality station.

Default hardware profile:

- `BME280` on I2C `SDA=GPIO8`, `SCL=GPIO9`
- `MQ1..MQ5` on ADC pins `GPIO0..GPIO4`
- Battery ADC on `GPIO5`

All pins and battery scaling live in `src/air_hardware_profile.h`.

The firmware publishes:

- `device/register`
- `device/{uuid}/air/data`
- `device/{uuid}/air/status`

Debug build:

- Use env `esp32c3_debug`
- The transport switches from MQTT to newline-delimited JSON over serial

