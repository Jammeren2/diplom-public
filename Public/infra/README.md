# MQTT Infrastructure

This directory contains the configuration for the MQTT/MQTTS broker.

## How to setup MQTTS

1. **Generate Certificates**:
   If you have `openssl` installed, run the PowerShell script:
   ```powershell
   cd mosquitto
   ./generate-certs.ps1
   ```
   **OR** use Docker to generate them (no local openssl needed):
   ```powershell
   cd mosquitto
   docker run --rm -v "${PWD}/certs:/certs" alpine sh -c "apk add --no-cache openssl && \
     openssl genrsa -out /certs/ca.key 2048 && \
     openssl req -new -x509 -days 3650 -key /certs/ca.key -out /certs/ca.crt -subj '/C=RU/ST=MSK/L=MSK/O=IoT/CN=localhost' && \
     openssl genrsa -out /certs/server.key 2048 && \
     openssl req -new -key /certs/server.key -out /certs/server.csr -subj '/C=RU/ST=MSK/L=MSK/O=IoT/CN=localhost' && \
     openssl x509 -req -days 3650 -in /certs/server.csr -CA /certs/ca.crt -CAkey /certs/ca.key -CAcreateserial -out /certs/server.crt"
   ```

2. **Start the Broker**:
   Run Docker Compose from the `infra` directory:
   ```bash
   docker-compose up -d
   ```

## Ports

- `1883`: Standard MQTT (Unencrypted)
- `8883`: MQTTS (Encrypted with SSL/TLS)

## Connection for Devices (ESP32/ESP8266)

To connect from your devices, you will need the content of `mosquitto/certs/ca.crt`. 
Use it in your Arduino/ESP-IDF code to verify the server's identity.
