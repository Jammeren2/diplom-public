from __future__ import annotations

from datetime import datetime
from decimal import Decimal
from typing import Any
from uuid import UUID

from pydantic import BaseModel, ConfigDict, Field


class DeviceEnvelope(BaseModel):
    model_config = ConfigDict(extra="allow")

    status: str = Field("ok", description="Device-side status marker")
    message: str = Field(..., description="Logical message type")
    uuid: UUID | str | None = Field(None, description="Optional device UUID echoed by firmware")


class ImpactStatusData(BaseModel):
    model_config = ConfigDict(extra="allow")

    vbat: float | None = Field(None, description="Battery voltage in volts")
    rssi: int | None = Field(None, description="Wi-Fi RSSI in dBm")
    uptime_ms: int | None = Field(None, ge=0, description="Device uptime in milliseconds")
    imu_freq: int | None = Field(None, ge=1, description="Current IMU polling frequency")
    light_threshold_g: float | None = Field(None, gt=0, description="Current light impact threshold")
    strong_threshold_g: float | None = Field(None, gt=0, description="Current strong impact threshold")
    buzzer_enabled: bool | None = Field(None, description="Whether buzzer is enabled")
    temp_c: float | None = Field(None, description="Current temperature in Celsius")


class ImpactStatusRequest(DeviceEnvelope):
    data: ImpactStatusData


class ImpactEventData(BaseModel):
    model_config = ConfigDict(extra="allow")

    level: str = Field(..., pattern="^(light|strong)$", description="Impact severity")
    accel: float = Field(..., gt=0, description="Acceleration magnitude in g")
    vbat: float | None = Field(None, description="Battery voltage at impact time")
    uptime_ms: int | None = Field(None, ge=0, description="Device uptime in milliseconds")


class ImpactEventRequest(DeviceEnvelope):
    data: ImpactEventData


class AirStatusData(BaseModel):
    model_config = ConfigDict(extra="allow")

    vbat: float | None = Field(None, description="Battery voltage in volts")
    rssi: int | None = Field(None, description="Wi-Fi RSSI in dBm")
    uptime_ms: int | None = Field(None, ge=0, description="Device uptime in milliseconds")
    sample_interval_ms: int | None = Field(None, ge=0, description="Air station sample interval")
    publish_interval_ms: int | None = Field(None, ge=0, description="Air station publish interval")
    status_interval_ms: int | None = Field(None, ge=0, description="Air station status interval")
    mq_enabled_mask: int | None = Field(None, ge=0, description="Air station MQ mask")
    mq_active: int | None = Field(None, ge=0, description="Count of active MQ channels")
    env_sensor_ok: bool | None = Field(None, description="Whether BME280 sensor is operational")
    bme280_ok: bool | None = Field(None, description="Whether BME280 sensor is operational")
    scd30_ok: bool | None = Field(None, description="Whether SCD30 sensor is operational")
    measurement_ready: bool | None = Field(None, description="Whether the device has a complete publishable reading")
    has_battery: bool | None = Field(None, description="Whether battery telemetry is present")
    battery_pct: int | None = Field(None, ge=0, le=100, description="Battery percentage")
    buzzer_enabled: bool | None = Field(None, description="Whether buzzer is enabled by remote configuration")


class AirStatusRequest(DeviceEnvelope):
    data: AirStatusData


class MqReadingPayload(BaseModel):
    index: int = Field(..., ge=0)
    label: str | None = None
    pin: int | None = None
    raw: int | None = Field(None, ge=0)
    mv: int | None = Field(None, ge=0)
    percent: int | None = Field(None, ge=0, le=100)


class AirSensorDataPayload(BaseModel):
    model_config = ConfigDict(extra="allow")

    env_ok: bool | None = Field(None, description="Whether environmental readings are valid")
    temp_c: float | None = Field(None, description="Temperature in Celsius")
    humidity_pct: float | None = Field(None, description="Relative humidity percent")
    pressure_hpa: float | None = Field(None, description="Atmospheric pressure in hPa")
    co2_ppm: int | None = Field(None, ge=0, description="CO2 concentration in ppm")
    battery_ok: bool | None = Field(None, description="Whether battery reading is valid")
    battery_v: float | None = Field(None, description="Battery voltage")
    battery_pct: int | None = Field(None, ge=0, le=100, description="Battery charge percent")
    rssi: int | None = Field(None, description="Wi-Fi RSSI in dBm")
    mq: list[MqReadingPayload] = Field(default_factory=list, description="MQ sensor readings")


class AirSensorDataRequest(DeviceEnvelope):
    data: AirSensorDataPayload


class MotionDistanceData(BaseModel):
    model_config = ConfigDict(extra="allow")

    distance_cm: float | None = Field(None, ge=0, description="Measured distance in centimeters")
    baseline_cm: float | None = Field(None, ge=0, description="Rolling baseline distance the deviation is measured against")
    deviation_cm: float | None = Field(None, ge=0, description="Absolute deviation from the baseline")
    rssi: int | None = Field(None, description="Wi-Fi RSSI in dBm")


class MotionDistanceRequest(DeviceEnvelope):
    data: MotionDistanceData


class LeakEventData(BaseModel):
    model_config = ConfigDict(extra="allow")

    event_type: str = Field(
        ...,
        pattern="^(temp_high|temp_low|leak|pressure_high|pressure_low)$",
        description="Type of alarm raised by the sensor",
    )
    temperature: float | None = Field(None, description="Temperature in Celsius at alarm time")
    humidity: float | None = Field(None, description="Relative humidity percent (BME280 only)")
    pressure: float | None = Field(None, description="Pressure reading at alarm time")
    adc_value: int | None = Field(None, ge=0, description="HW-038 raw ADC value at alarm time")
    rssi: int | None = Field(None, description="Wi-Fi RSSI in dBm")


class LeakEventRequest(DeviceEnvelope):
    data: LeakEventData


class LeakStatusData(BaseModel):
    model_config = ConfigDict(extra="allow")

    temperature: float | None = Field(None, description="Latest temperature in Celsius")
    humidity: float | None = Field(None, description="Latest relative humidity percent")
    pressure: float | None = Field(None, description="Latest pressure reading")
    adc_value: int | None = Field(None, ge=0, description="Latest HW-038 ADC value")
    sensor_kind: str | None = Field(None, description="Detected environmental sensor (bme280/bmp280/none)")
    rssi: int | None = Field(None, description="Wi-Fi RSSI in dBm")
    uptime_ms: int | None = Field(None, ge=0, description="Device uptime in milliseconds")


class LeakStatusRequest(DeviceEnvelope):
    data: LeakStatusData


class TelemetryAccepted(BaseModel):
    device_uuid: UUID
    recorded_at: datetime


class PhotoAccepted(BaseModel):
    device_uuid: UUID
    photo_id: int
    recorded_at: datetime
    stored_on_sd: bool


class MotionPhotoRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    id: int
    device_uuid: UUID
    timestamp: datetime
    trigger: str
    distance_cm: Decimal | None
    baseline_cm: Decimal | None
    image_filename: str | None
    image_mime_type: str | None
    image_size_bytes: int | None
    stored_on_sd: bool
    payload: dict[str, Any]


class LeakEventRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    id: int
    device_uuid: UUID
    timestamp: datetime
    event_type: str
    temperature: Decimal | None
    humidity: Decimal | None
    pressure: Decimal | None
    adc_value: int | None
    payload: dict[str, Any]


class ImpactEventRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    id: int
    device_uuid: UUID
    timestamp: datetime
    acceleration: Decimal
    severity: str
    vbat: Decimal | None
    payload: dict[str, Any]


class SensorDataRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    id: int
    device_uuid: UUID
    timestamp: datetime
    temperature: Decimal | None
    humidity: Decimal | None
    pressure: Decimal | None
    co2_ppm: int | None
    vbat: Decimal | None
    rssi: int | None
    payload: dict[str, Any]


class ImpactHistoryResponse(BaseModel):
    items: list[ImpactEventRead]
    total: int
    total_available: int
    limit: int
    offset: int
    has_more: bool
    available_from: datetime | None
    available_to: datetime | None


class SensorHistoryResponse(BaseModel):
    items: list[SensorDataRead]
    total: int
    total_available: int
    limit: int
    offset: int
    has_more: bool
    available_from: datetime | None
    available_to: datetime | None


class LeakHistoryResponse(BaseModel):
    items: list[LeakEventRead]
    total: int
    total_available: int
    limit: int
    offset: int
    has_more: bool
    available_from: datetime | None
    available_to: datetime | None


class PhotoHistoryResponse(BaseModel):
    items: list[MotionPhotoRead]
    total: int
    total_available: int
    limit: int
    offset: int
    has_more: bool
    available_from: datetime | None
    available_to: datetime | None
