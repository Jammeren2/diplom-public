from __future__ import annotations

from datetime import datetime
from decimal import Decimal
from typing import Any
from uuid import UUID

from pydantic import BaseModel, ConfigDict, Field, model_validator

from app.schemas.telemetry import ImpactEventRead, LeakEventRead, MotionPhotoRead, SensorDataRead


class DeviceRegisterRequest(BaseModel):
    model_config = ConfigDict(
        extra="ignore",
        json_schema_extra={
            "example": {
                "type": "ImpactDetector",
                "hash": "v2:ImpactDetector:5D9A44",
                "claim_hash": 12345678,
                "hardware_identity": "esp8266:5D9A44",
            }
        },
    )

    type: str = Field(..., min_length=3, max_length=64, description="Device type identifier, for example ImpactDetector")
    hash: int | str = Field(..., description="Stable unique hardware hash used during claim flow")
    claim_hash: int | str | None = Field(
        None,
        description="Legacy Wi-Fi claim hash computed from SSID and password length",
    )
    hardware_identity: str | None = Field(
        None,
        min_length=1,
        max_length=128,
        description="Optional raw stable device identity, for example chip id or MAC",
    )
    chip_id: int | str | None = Field(
        None,
        description="Optional board chip id kept in registration payload for diagnostics",
    )


class DeviceAuthRequest(BaseModel):
    device_uuid: UUID = Field(..., description="Previously assigned UUID of the device")
    hardware_hash: int | str | None = Field(
        None,
        description="Optional current device hardware hash kept for backward compatibility",
    )
    next_hardware_hash: int | str | None = Field(
        None,
        description="Optional replacement hash that can be updated using only device_uuid",
    )
    claim_hash: int | str | None = Field(
        None,
        description="Optional Wi-Fi claim hash to keep dashboard claim flow independent from hardware identity",
    )


class DeviceClaimRequest(BaseModel):
    ssid: str | None = Field(None, min_length=1, max_length=128, description="Wi-Fi SSID used to compute claim hash")
    password_length: int | None = Field(
        None,
        ge=0,
        le=128,
        description="Length of Wi-Fi password used to compute claim hash",
    )
    device_name: str | None = Field(None, min_length=1, max_length=128, description="Optional user-defined device name")

    @model_validator(mode="after")
    def validate_claim_key(self) -> "DeviceClaimRequest":
        if self.ssid is None or self.password_length is None:
            raise ValueError("ssid and password_length must be provided")
        return self


class DeviceTokenResponse(BaseModel):
    device_uuid: UUID
    access_token: str
    token_type: str = "bearer"
    access_expires_in: int


class DeviceRegistrationSuccess(BaseModel):
    uuid: UUID
    access_token: str
    token_type: str = "bearer"
    access_expires_in: int


class DeviceRegistrationPending(BaseModel):
    uuid: UUID
    claim_status: str


class DeviceListItem(BaseModel):
    uuid: UUID
    name: str
    device_type: str
    hardware_hash: str
    access_level: str
    owner_username: str | None
    is_authorized: bool
    battery_level: Decimal | None
    last_seen: datetime | None
    created_at: datetime
    configuration: dict[str, Any]
    last_status_payload: dict[str, Any]


class DeviceShareRequest(BaseModel):
    username: str = Field(..., min_length=3, max_length=64, description="Dashboard username to grant viewer access")


class DeviceShareResponse(BaseModel):
    device_uuid: UUID
    username: str
    access_level: str = "viewer"


class DeviceClaimResponse(BaseModel):
    device: DeviceListItem


class DeviceConfigResponse(BaseModel):
    device_uuid: UUID
    device_type: str
    configuration: dict[str, Any]


class DeviceConfigUpdateRequest(BaseModel):
    imu_freq: int | None = Field(None, ge=1, le=1000, description="Impact detector IMU polling frequency in Hz")
    light_threshold_g: float | None = Field(None, gt=0, description="Threshold for light impact")
    strong_threshold_g: float | None = Field(None, gt=0, description="Threshold for strong impact")
    buzzer_enabled: bool | None = Field(None, description="Enable device buzzer")
    sample_interval_ms: int | None = Field(None, ge=100, le=600000, description="Air station sample interval")
    publish_interval_ms: int | None = Field(None, ge=100, le=600000, description="Air station publish interval")
    status_interval_ms: int | None = Field(None, ge=100, le=600000, description="Air station status interval")
    mq_enabled_mask: int | None = Field(None, ge=0, le=255, description="Bitmask of enabled MQ sensors")
    battery_divider_ratio: float | None = Field(None, gt=0, description="Battery divider ratio")
    battery_empty_voltage: float | None = Field(None, gt=0, description="Battery voltage that maps to 0 percent")
    battery_full_voltage: float | None = Field(None, gt=0, description="Battery voltage that maps to 100 percent")

    # AirQualityStation telemetry alert thresholds (weak / strong tiers)
    alert_co2_enabled: bool | None = Field(None, description="Enable CO2 threshold alerts")
    alert_co2_weak: int | None = Field(None, ge=1, description="CO2 ppm threshold for a weak alert")
    alert_co2_strong: int | None = Field(None, ge=1, description="CO2 ppm threshold for a strong alert")
    alert_temperature_enabled: bool | None = Field(None, description="Enable temperature threshold alerts")
    alert_temperature_weak: float | None = Field(None, description="Temperature (°C) threshold for a weak alert")
    alert_temperature_strong: float | None = Field(None, description="Temperature (°C) threshold for a strong alert")
    alert_humidity_enabled: bool | None = Field(None, description="Enable humidity threshold alerts")
    alert_humidity_weak: float | None = Field(None, ge=0, le=100, description="Humidity (%) threshold for a weak alert")
    alert_humidity_strong: float | None = Field(None, ge=0, le=100, description="Humidity (%) threshold for a strong alert")
    alert_pressure_enabled: bool | None = Field(None, description="Enable pressure threshold alerts")
    alert_pressure_weak: float | None = Field(None, gt=0, description="Pressure (hPa) threshold for a weak alert")
    alert_pressure_strong: float | None = Field(None, gt=0, description="Pressure (hPa) threshold for a strong alert")

    # MotionCamera (ESP32-CAM + HY-SRF05)
    distance_sensitivity_cm: float | None = Field(
        None,
        gt=0,
        le=450,
        description="Distance deviation (cm) from the rolling baseline that triggers a photo",
    )
    measure_interval_ms: int | None = Field(None, ge=50, le=600000, description="Ultrasonic measurement interval")
    jpeg_quality: int | None = Field(None, ge=4, le=63, description="OV2640 JPEG quality (lower is better quality)")
    led_flash_enabled: bool | None = Field(None, description="Enable the on-board flash LED while capturing")

    # IRController (Electra air conditioner)
    default_temp: int | None = Field(None, ge=16, le=30, description="Default target temperature in Celsius")
    poll_interval_ms: int | None = Field(None, ge=500, le=600000, description="IR command poll interval")

    # WaterLeakSensor (BME/BMP280 + HW-038)
    temp_min: float | None = Field(None, description="Lower critical temperature threshold in Celsius")
    temp_max: float | None = Field(None, description="Upper critical temperature threshold in Celsius")
    pressure_min: float | None = Field(None, description="Lower critical pressure threshold")
    pressure_max: float | None = Field(None, description="Upper critical pressure threshold")
    leak_adc_threshold: int | None = Field(None, ge=0, le=1024, description="HW-038 ADC threshold above which water is detected")

    @model_validator(mode="after")
    def validate_payload(self) -> "DeviceConfigUpdateRequest":
        if not self.model_dump(exclude_none=True):
            raise ValueError("At least one configuration field must be provided")
        return self


class DeviceDetail(DeviceListItem):
    registration_payload: dict[str, Any]
    recent_impacts: list[ImpactEventRead]
    recent_sensor_data: list[SensorDataRead]
    recent_photos: list[MotionPhotoRead]
    recent_leak_events: list[LeakEventRead]
