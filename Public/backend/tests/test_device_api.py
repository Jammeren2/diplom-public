from __future__ import annotations

from httpx import AsyncClient
from sqlalchemy import func, select, text

from app.models.history import AirSensorData
from tests.helpers import (
    assert_ok_response,
    build_auth_headers,
    compute_crc32_hardware_hash,
    register_dashboard_user,
)


async def test_impact_device_claim_config_and_telemetry_flow(client: AsyncClient) -> None:
    user_data = await register_dashboard_user(client, username_prefix="impact_owner")
    user_headers = build_auth_headers(user_data["access_token"])

    ssid = "FactoryNet"
    password_length = 12
    hardware_hash = compute_crc32_hardware_hash(ssid, password_length)

    register_payload = {
        "type": "ImpactDetector",
        "hash": hardware_hash,
    }

    first_register_response = await client.post("/api/v1/devices/register", json=register_payload)
    assert first_register_response.status_code == 200, first_register_response.text
    first_register_json = first_register_response.json()
    assert first_register_json["status"] == "info"
    assert first_register_json["data"]["uuid"]
    assert first_register_json["data"]["claim_status"] == "pending"
    pending_device_uuid = first_register_json["data"]["uuid"]

    claim_response = await client.post(
        "/api/v1/devices/claim",
        headers=user_headers,
        json={
            "ssid": ssid,
            "password_length": password_length,
            "device_name": "Helmet impact sensor",
        },
    )
    claim_payload = assert_ok_response(claim_response)
    assert claim_payload["data"]["device"]["name"] == "Helmet impact sensor"
    assert claim_payload["data"]["device"]["device_type"] == "ImpactDetector"
    assert claim_payload["data"]["device"]["uuid"] == pending_device_uuid

    second_register_response = await client.post("/api/v1/devices/register", json=register_payload)
    second_register_payload = assert_ok_response(second_register_response)
    device_data = second_register_payload["data"]
    device_uuid = device_data["uuid"]
    device_headers = build_auth_headers(device_data["access_token"])
    assert device_data["access_expires_in"] == 1800

    heartbeat_response = await client.post(
        f"/api/v1/devices/{device_uuid}/impact/status",
        headers=device_headers,
        json={
            "status": "ok",
            "message": "heartbeat",
            "uuid": device_uuid,
            "data": {
                "vbat": 3.92,
                "rssi": -57,
                "uptime_ms": 1500,
                "imu_freq": 100,
                "light_threshold_g": 1.25,
                "strong_threshold_g": 3.0,
                "buzzer_enabled": True,
                "temp_c": 28.5,
            },
        },
    )
    assert_ok_response(heartbeat_response)

    impact_response = await client.post(
        f"/api/v1/devices/{device_uuid}/impact/event",
        headers=device_headers,
        json={
            "status": "ok",
            "message": "impact",
            "uuid": device_uuid,
            "data": {
                "level": "strong",
                "accel": 4.73,
                "vbat": 3.91,
                "uptime_ms": 1700,
            },
        },
    )
    assert_ok_response(impact_response)

    devices_response = await client.get("/api/v1/devices", headers=user_headers)
    devices_payload = assert_ok_response(devices_response)
    assert len(devices_payload["data"]) == 1
    assert devices_payload["data"][0]["uuid"] == device_uuid
    assert devices_payload["data"][0]["name"] == "Helmet impact sensor"

    detail_response = await client.get(f"/api/v1/devices/{device_uuid}", headers=user_headers)
    detail_payload = assert_ok_response(detail_response)
    assert detail_payload["data"]["recent_impacts"][0]["severity"] == "strong"
    assert detail_payload["data"]["last_status_payload"]["message"] == "impact"

    update_config_response = await client.put(
        f"/api/v1/devices/{device_uuid}/config",
        headers=user_headers,
        json={"imu_freq": 200, "buzzer_enabled": False},
    )
    update_config_payload = assert_ok_response(update_config_response)
    assert update_config_payload["data"]["configuration"]["imu_freq"] == 200
    assert update_config_payload["data"]["configuration"]["buzzer_enabled"] is False
    assert update_config_payload["data"]["configuration"] == {
        "imu_freq": 200,
        "buzzer_enabled": False,
    }

    device_config_response = await client.get(
        f"/api/v1/devices/{device_uuid}/config",
        headers=device_headers,
    )
    device_config_payload = assert_ok_response(device_config_response)
    assert device_config_payload["data"]["configuration"] == {
        "imu_freq": 200,
        "buzzer_enabled": False,
    }

    impact_history_response = await client.get(
        f"/api/v1/devices/{device_uuid}/impacts",
        headers=user_headers,
    )
    impact_history_payload = assert_ok_response(impact_history_response)
    assert len(impact_history_payload["data"]) == 1
    assert impact_history_payload["data"][0]["severity"] == "strong"


async def test_air_station_auth_and_sensor_history_flow(client: AsyncClient, session_factory) -> None:
    user_data = await register_dashboard_user(client, username_prefix="air_owner")
    user_headers = build_auth_headers(user_data["access_token"])

    ssid = "WorkshopNet"
    password_length = 11
    hardware_hash = compute_crc32_hardware_hash(ssid, password_length)
    register_payload = {
        "type": "AirQualityStation",
        "hash": hardware_hash,
    }

    initial_register_response = await client.post("/api/v1/devices/register", json=register_payload)
    assert initial_register_response.status_code == 200, initial_register_response.text
    assert initial_register_response.json()["status"] == "info"
    pending_device_uuid = initial_register_response.json()["data"]["uuid"]

    claim_response = await client.post(
        "/api/v1/devices/claim",
        headers=user_headers,
        json={"ssid": ssid, "password_length": password_length, "device_name": "Workshop air station"},
    )
    claim_payload = assert_ok_response(claim_response)
    device_uuid = claim_payload["data"]["device"]["uuid"]
    assert device_uuid == pending_device_uuid

    second_register_response = await client.post("/api/v1/devices/register", json=register_payload)
    second_register_payload = assert_ok_response(second_register_response)
    assert second_register_payload["data"]["uuid"] == device_uuid
    assert second_register_payload["data"]["access_expires_in"] == 1800

    auth_response = await client.post(
        "/api/v1/devices/auth",
        json={
            "device_uuid": device_uuid,
            "hardware_hash": hardware_hash,
            "next_hardware_hash": "air-hash-778899-updated",
        },
    )
    auth_payload = assert_ok_response(auth_response)
    device_headers = build_auth_headers(auth_payload["data"]["access_token"])
    assert auth_payload["data"]["access_expires_in"] == 1800

    wrong_endpoint_response = await client.post(
        f"/api/v1/devices/{device_uuid}/impact/status",
        headers=device_headers,
        json={
            "status": "ok",
            "message": "heartbeat",
            "uuid": device_uuid,
            "data": {
                "vbat": 4.08,
                "rssi": -49,
                "uptime_ms": 3200,
                "imu_freq": 100,
                "light_threshold_g": 1.25,
                "strong_threshold_g": 3.0,
                "buzzer_enabled": False,
                "temp_c": 24.1,
            },
        },
    )
    assert wrong_endpoint_response.status_code == 403, wrong_endpoint_response.text

    air_data_response = await client.post(
        f"/api/v1/devices/{device_uuid}/air/data",
        headers=device_headers,
        json={
            "status": "ok",
            "message": "sensor_data",
            "uuid": device_uuid,
            "data": {
                "env_ok": True,
                "temp_c": 24.1,
                "humidity_pct": 42.6,
                "pressure_hpa": 754.3,
                "co2_ppm": 611,
                "battery_ok": True,
                "battery_v": 4.08,
                "battery_pct": 86,
                "mq": [
                    {"index": 0, "label": "MQ-1", "pin": 0, "raw": 511, "mv": 1650, "percent": 63},
                    {"index": 1, "label": "MQ-2", "pin": 1, "raw": 384, "mv": 1240, "percent": 48},
                ],
            },
        },
    )
    assert_ok_response(air_data_response)

    async with session_factory() as session:
        row_count = await session.scalar(select(func.count()).select_from(AirSensorData))
        assert row_count == 1
        stored_co2 = await session.scalar(text('SELECT "CO2_ppm" FROM airsensor_data LIMIT 1'))
        assert stored_co2 == 611

    air_status_response = await client.post(
        f"/api/v1/devices/{device_uuid}/air/status",
        headers=device_headers,
        json={
            "status": "ok",
            "message": "heartbeat",
            "uuid": device_uuid,
            "data": {
                "vbat": 4.08,
                "rssi": -49,
                "uptime_ms": 3200,
                "sample_interval_ms": 2000,
                "publish_interval_ms": 5000,
                "status_interval_ms": 10000,
                "mq_enabled_mask": 31,
                "mq_active": 0,
                "env_sensor_ok": True,
                "bme280_ok": True,
                "scd30_ok": True,
                "measurement_ready": True,
                "has_battery": True,
                "battery_pct": 86,
            },
        },
    )
    assert_ok_response(air_status_response)

    async with session_factory() as session:
        row_count = await session.scalar(select(func.count()).select_from(AirSensorData))
        assert row_count == 1

    sensor_history_response = await client.get(
        f"/api/v1/devices/{device_uuid}/sensor-data",
        headers=user_headers,
    )
    sensor_history_payload = assert_ok_response(sensor_history_response)
    assert len(sensor_history_payload["data"]) == 1
    assert sensor_history_payload["data"][0]["payload"]["message"] == "sensor_data"
    assert sensor_history_payload["data"][0]["co2_ppm"] == 611
    assert "gas_level" not in sensor_history_payload["data"][0]

    detail_response = await client.get(f"/api/v1/devices/{device_uuid}", headers=user_headers)
    detail_payload = assert_ok_response(detail_response)
    assert detail_payload["data"]["device_type"] == "AirQualityStation"
    assert detail_payload["data"]["hardware_hash"] == "air-hash-778899-updated"
    assert detail_payload["data"]["recent_sensor_data"][0]["co2_ppm"] == 611
    assert detail_payload["data"]["recent_sensor_data"][0]["payload"]["data"]["battery_pct"] == 86
    assert detail_payload["data"]["last_status_payload"]["data"]["measurement_ready"] is True

    update_config_response = await client.put(
        f"/api/v1/devices/{device_uuid}/config",
        headers=user_headers,
        json={"sample_interval_ms": 2500, "buzzer_enabled": True},
    )
    update_config_payload = assert_ok_response(update_config_response)
    assert update_config_payload["data"]["configuration"] == {
        "sample_interval_ms": 2500,
        "buzzer_enabled": True,
    }

    device_config_response = await client.get(
        f"/api/v1/devices/{device_uuid}/config",
        headers=device_headers,
    )
    device_config_payload = assert_ok_response(device_config_response)
    assert device_config_payload["data"]["configuration"] == {
        "sample_interval_ms": 2500,
        "buzzer_enabled": True,
    }


async def test_devices_with_same_wifi_claim_separately_by_unique_hardware_hash(client: AsyncClient) -> None:
    user_data = await register_dashboard_user(client, username_prefix="multi_device_owner")
    user_headers = build_auth_headers(user_data["access_token"])

    ssid = "SharedFactoryWifi"
    password_length = 12
    claim_hash = compute_crc32_hardware_hash(ssid, password_length)
    first_hash = "v2:ImpactDetector:5D9A44"
    second_hash = "v2:AirQualityStation:A1B2C3D4E5F6"

    first_register_response = await client.post(
        "/api/v1/devices/register",
        json={
            "type": "ImpactDetector",
            "hash": first_hash,
            "claim_hash": claim_hash,
            "hardware_identity": "esp8266:5D9A44",
        },
    )
    assert first_register_response.status_code == 200, first_register_response.text
    first_register_payload = first_register_response.json()
    assert first_register_payload["status"] == "info"

    second_register_response = await client.post(
        "/api/v1/devices/register",
        json={
            "type": "AirQualityStation",
            "hash": second_hash,
            "claim_hash": claim_hash,
            "hardware_identity": "esp32c3:A1B2C3D4E5F6",
        },
    )
    assert second_register_response.status_code == 200, second_register_response.text
    second_register_payload = second_register_response.json()
    assert second_register_payload["status"] == "info"

    assert first_register_payload["data"]["uuid"] != second_register_payload["data"]["uuid"]

    first_claim_response = await client.post(
        "/api/v1/devices/claim",
        headers=user_headers,
        json={"ssid": ssid, "password_length": password_length, "device_name": "Impact unit"},
    )
    second_claim_response = await client.post(
        "/api/v1/devices/claim",
        headers=user_headers,
        json={"ssid": ssid, "password_length": password_length, "device_name": "Air unit"},
    )
    first_claim_payload = assert_ok_response(first_claim_response)
    second_claim_payload = assert_ok_response(second_claim_response)

    assert first_claim_payload["data"]["device"]["uuid"] == first_register_payload["data"]["uuid"]
    assert second_claim_payload["data"]["device"]["uuid"] == second_register_payload["data"]["uuid"]

    devices_response = await client.get("/api/v1/devices", headers=user_headers)
    devices_payload = assert_ok_response(devices_response)
    assert {item["hardware_hash"] for item in devices_payload["data"]} == {first_hash, second_hash}


async def test_register_rejects_legacy_hash_collision_between_device_types(client: AsyncClient) -> None:
    legacy_hash = compute_crc32_hardware_hash("SharedWifi", 12)

    first_register_response = await client.post(
        "/api/v1/devices/register",
        json={"type": "ImpactDetector", "hash": legacy_hash},
    )
    assert first_register_response.status_code == 200, first_register_response.text
    first_register_payload = first_register_response.json()
    assert first_register_payload["status"] == "info"

    second_register_response = await client.post(
        "/api/v1/devices/register",
        json={"type": "AirQualityStation", "hash": legacy_hash},
    )
    assert second_register_response.status_code == 409, second_register_response.text

    repeat_first_response = await client.post(
        "/api/v1/devices/register",
        json={"type": "ImpactDetector", "hash": legacy_hash},
    )
    assert repeat_first_response.status_code == 200, repeat_first_response.text
    repeat_first_payload = repeat_first_response.json()
    assert repeat_first_payload["status"] == "info"
    assert repeat_first_payload["data"]["uuid"] == first_register_payload["data"]["uuid"]


async def test_device_auth_requires_matching_hardware_hash(client: AsyncClient) -> None:
    user_data = await register_dashboard_user(client, username_prefix="hash_auth_owner")
    user_headers = build_auth_headers(user_data["access_token"])
    ssid = "AuthWifi"
    password_length = 10
    claim_hash = compute_crc32_hardware_hash(ssid, password_length)
    hardware_hash = "v2:AirQualityStation:112233445566"

    register_response = await client.post(
        "/api/v1/devices/register",
        json={"type": "AirQualityStation", "hash": hardware_hash, "claim_hash": claim_hash},
    )
    assert register_response.status_code == 200, register_response.text
    register_payload = register_response.json()
    assert register_payload["status"] == "info"

    claim_response = await client.post(
        "/api/v1/devices/claim",
        headers=user_headers,
        json={"ssid": ssid, "password_length": password_length},
    )
    assert_ok_response(claim_response)

    auth_response = await client.post(
        "/api/v1/devices/auth",
        json={"device_uuid": register_payload["data"]["uuid"], "hardware_hash": "v2:AirQualityStation:BAD"},
    )
    assert auth_response.status_code == 409, auth_response.text
