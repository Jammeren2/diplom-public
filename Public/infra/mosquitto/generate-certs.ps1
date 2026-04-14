# Script to generate self-signed certificates for Mosquitto MQTTS
$CertDir = "./certs"
if (-not (Test-Path $CertDir)) { New-Item -ItemType Directory -Path $CertDir }

# Configuration
$Country = "RU"
$State = "Moscow"
$Location = "Moscow"
$Organization = "MyIoTProject"
$CommonName = "localhost" # or your server IP/domain

Write-Host "Generating CA certificate..."
openssl genrsa -out "$CertDir/ca.key" 2048
openssl req -new -x509 -days 3650 -key "$CertDir/ca.key" -out "$CertDir/ca.crt" -subj "/C=$Country/ST=$State/L=$Location/O=$Organization/CN=$CommonName"

Write-Host "Generating Server certificate..."
openssl genrsa -out "$CertDir/server.key" 2048
openssl req -new -key "$CertDir/server.key" -out "$CertDir/server.csr" -subj "/C=$Country/ST=$State/L=$Location/O=$Organization/CN=$CommonName"
openssl x509 -req -days 3650 -in "$CertDir/server.csr" -CA "$CertDir/ca.crt" -CAkey "$CertDir/ca.key" -CAcreateserial -out "$CertDir/server.crt"

Write-Host "Certificates generated in $CertDir"
Write-Host "Note: For ESP32/ESP8266, you will need to use ca.crt to verify the server."
