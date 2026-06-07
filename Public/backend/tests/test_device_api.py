from __future__ import annotations

from datetime import datetime, timedelta, timezone
from decimal import Decimal
from uuid import UUID

from httpx import AsyncClient
from sqlalchemy import func, select, text

from app.models.history import AirSensorData, ImpactEvent
from tests.helpers import (
    assert_ok_response,
    build_auth_headers,
    compute_crc32_hardware_hash,
    register_dashboard_user,
)


async def _claim_test_device(
    client: AsyncClient,
    user_headers: dict[str, str],
    *,
    device_type: str,
    ssid: str,
    password_length: int,
    name: str,
) -> str:
    hardware_hash = compute_crc32_hardware_hash(ssid, password_length)
    register_response = await client.post("/api/v1/devices/register", json={"type": device_type, "hash": hardware_hash})
    assert register_response.status_code == 200, register_response.text

    claim_response = await client.post(
        "/api/v1/devices/claim",
        headers=user_headers,
        json={"ssid": ssid, "password_length": password_length, "device_name": name},
    )
    claim_payload = assert_ok_response(claim_response)
    return claim_payload["data"]["device"]["uuid"]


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


async def test_dashboard_history_filters_metadata_and_legacy_lists(client: AsyncClient, session_factory) -> None:
    user_data = await register_dashboard_user(client, username_prefix="history_owner")
    user_headers = build_auth_headers(user_data["access_token"])
    device_uuid = await _claim_test_device(
        client,
        user_headers,
        device_type="AirQualityStation",
        ssid="HistoryNet",
        password_length=14,
        name="History station",
    )

    now = datetime.now(timezone.utc)
    async with session_factory() as session:
        session.add_all(
            [
                ImpactEvent(
                    device_uuid=UUID(device_uuid),
                    timestamp=now - timedelta(hours=3),
                    acceleration=Decimal("1.2000"),
                    severity="light",
                    vbat=Decimal("4.010"),
                    payload={"source": "seed", "index": 1},
                ),
                ImpactEvent(
                    device_uuid=UUID(device_uuid),
                    timestamp=now - timedelta(hours=1),
                    acceleration=Decimal("4.5000"),
                    severity="strong",
                    vbat=Decimal("3.820"),
                    payload={"source": "seed", "index": 2},
                ),
                ImpactEvent(
                    device_uuid=UUID(device_uuid),
                    timestamp=now - timedelta(minutes=10),
                    acceleration=Decimal("6.0000"),
                    severity="strong",
                    vbat=Decimal("3.610"),
                    payload={"source": "seed", "index": 3},
                ),
                AirSensorData(
                    device_uuid=UUID(device_uuid),
                    timestamp=now - timedelta(hours=2),
                    temperature=Decimal("24.10"),
                    humidity=Decimal("42.60"),
                    pressure=Decimal("754.30"),
                    co2_ppm=611,
                    vbat=Decimal("4.080"),
                    rssi=-49,
                    payload={"source": "seed", "index": 1},
                ),
                AirSensorData(
                    device_uuid=UUID(device_uuid),
                    timestamp=now - timedelta(hours=1),
                    temperature=Decimal("23.50"),
                    humidity=Decimal("45.10"),
                    pressure=Decimal("755.20"),
                    co2_ppm=850,
                    vbat=Decimal("3.980"),
                    rssi=-52,
                    payload={"source": "seed", "index": 2},
                ),
                AirSensorData(
                    device_uuid=UUID(device_uuid),
                    timestamp=now - timedelta(minutes=5),
                    temperature=Decimal("28.20"),
                    humidity=Decimal("39.90"),
                    pressure=Decimal("753.80"),
                    co2_ppm=920,
                    vbat=Decimal("3.870"),
                    rssi=-61,
                    payload={"source": "seed", "index": 3},
                ),
            ]
        )
        await session.commit()

    impact_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/impacts",
        headers=user_headers,
        params={
            "start_at": (now - timedelta(hours=2)).isoformat(),
            "end_at": now.isoformat(),
            "severity": "strong",
            "limit": 1,
            "offset": 0,
            "order": "asc",
        },
    )
    impact_payload = assert_ok_response(impact_response)
    impact_data = impact_payload["data"]
    assert impact_data["total"] == 2
    assert impact_data["total_available"] == 3
    assert impact_data["has_more"] is True
    assert len(impact_data["items"]) == 1
    assert impact_data["items"][0]["severity"] == "strong"
    assert impact_data["items"][0]["acceleration"] == "4.5000"
    assert impact_data["available_from"] is not None
    assert impact_data["available_to"] is not None

    second_page_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/impacts",
        headers=user_headers,
        params={"severity": "strong", "limit": 1, "offset": 1, "order": "asc"},
    )
    second_page_data = assert_ok_response(second_page_response)["data"]
    assert second_page_data["has_more"] is False
    assert second_page_data["items"][0]["acceleration"] == "6.0000"

    sensor_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/sensor-data",
        headers=user_headers,
        params={"min_co2_ppm": 700, "max_temperature": 25, "limit": 10},
    )
    sensor_data = assert_ok_response(sensor_response)["data"]
    assert sensor_data["total"] == 1
    assert sensor_data["total_available"] == 3
    assert sensor_data["items"][0]["co2_ppm"] == 850

    legacy_impacts_response = await client.get(f"/api/v1/devices/{device_uuid}/impacts", headers=user_headers)
    assert len(assert_ok_response(legacy_impacts_response)["data"]) == 3

    legacy_sensor_response = await client.get(f"/api/v1/devices/{device_uuid}/sensor-data", headers=user_headers)
    assert len(assert_ok_response(legacy_sensor_response)["data"]) == 3


async def test_dashboard_history_downsamples_limit_1000_across_full_range(
    client: AsyncClient,
    session_factory,
) -> None:
    user_data = await register_dashboard_user(client, username_prefix="history_downsample_owner")
    user_headers = build_auth_headers(user_data["access_token"])
    device_uuid = await _claim_test_device(
        client,
        user_headers,
        device_type="AirQualityStation",
        ssid="DownsampleNet",
        password_length=16,
        name="Downsample station",
    )

    total_rows = 1005
    start_at = datetime.now(timezone.utc) - timedelta(days=7)
    async with session_factory() as session:
        session.add_all(
            [
                AirSensorData(
                    device_uuid=UUID(device_uuid),
                    timestamp=start_at + timedelta(minutes=10 * index),
                    temperature=Decimal("20.00") + (Decimal(index % 100) / Decimal("10")),
                    humidity=Decimal("40.00"),
                    pressure=Decimal("755.00"),
                    co2_ppm=400 + index,
                    vbat=Decimal("3.900"),
                    rssi=-55,
                    payload={"source": "downsample", "index": index},
                )
                for index in range(total_rows)
            ]
            + [
                ImpactEvent(
                    device_uuid=UUID(device_uuid),
                    timestamp=start_at + timedelta(minutes=10 * index),
                    acceleration=Decimal("1.0000") + (Decimal(index % 100) / Decimal("10")),
                    severity="strong" if index % 7 == 0 else "light",
                    vbat=Decimal("3.800"),
                    payload={"source": "downsample", "index": index},
                )
                for index in range(total_rows)
            ]
        )
        await session.commit()

    end_at = start_at + timedelta(minutes=10 * (total_rows - 1), seconds=1)
    sensor_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/sensor-data",
        headers=user_headers,
        params={
            "start_at": start_at.isoformat(),
            "end_at": end_at.isoformat(),
            "limit": 1000,
            "order": "asc",
        },
    )
    sensor_data = assert_ok_response(sensor_response)["data"]
    assert sensor_data["total"] == total_rows
    assert sensor_data["total_available"] == total_rows
    assert len(sensor_data["items"]) == 1000
    assert sensor_data["has_more"] is False
    assert sensor_data["items"][0]["timestamp"] < sensor_data["items"][-1]["timestamp"]
    assert sensor_data["items"][0]["timestamp"] <= (start_at + timedelta(minutes=20)).isoformat()
    assert sensor_data["items"][-1]["co2_ppm"] == 400 + total_rows - 1

    impact_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/impacts",
        headers=user_headers,
        params={
            "start_at": start_at.isoformat(),
            "end_at": end_at.isoformat(),
            "limit": 1000,
            "order": "asc",
        },
    )
    impact_data = assert_ok_response(impact_response)["data"]
    assert impact_data["total"] == total_rows
    assert impact_data["total_available"] == total_rows
    assert len(impact_data["items"]) == 1000
    assert impact_data["has_more"] is False
    assert impact_data["items"][0]["timestamp"] < impact_data["items"][-1]["timestamp"]
    assert impact_data["items"][-1]["payload"]["index"] == total_rows - 1


async def test_dashboard_history_rejects_invalid_range_and_other_user(client: AsyncClient) -> None:
    owner_data = await register_dashboard_user(client, username_prefix="history_owner_a")
    owner_headers = build_auth_headers(owner_data["access_token"])
    other_data = await register_dashboard_user(client, username_prefix="history_owner_b")
    other_headers = build_auth_headers(other_data["access_token"])
    device_uuid = await _claim_test_device(
        client,
        owner_headers,
        device_type="ImpactDetector",
        ssid="PrivateHistoryNet",
        password_length=9,
        name="Private detector",
    )

    now = datetime.now(timezone.utc)
    invalid_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/impacts",
        headers=owner_headers,
        params={
            "start_at": now.isoformat(),
            "end_at": (now - timedelta(minutes=5)).isoformat(),
        },
    )
    assert invalid_response.status_code == 400, invalid_response.text

    forbidden_response = await client.get(
        f"/api/v1/devices/{device_uuid}/history/impacts",
        headers=other_headers,
    )
    assert forbidden_response.status_code == 404, forbidden_response.text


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


async def test_owner_can_share_device_by_login_and_delete_only_own_device(client: AsyncClient) -> None:
    owner_data = await register_dashboard_user(client, username_prefix="share_owner")
    owner_headers = build_auth_headers(owner_data["access_token"])
    viewer_data = await register_dashboard_user(client, username_prefix="share_viewer")
    viewer_headers = build_auth_headers(viewer_data["access_token"])
    stranger_data = await register_dashboard_user(client, username_prefix="share_stranger")

    device_uuid = await _claim_test_device(
        client,
        owner_headers,
        device_type="ImpactDetector",
        ssid="ShareNet",
        password_length=12,
        name="Shared detector",
    )

    share_response = await client.post(
        f"/api/v1/devices/{device_uuid}/share",
        headers=owner_headers,
        json={"username": viewer_data["user"]["username"]},
    )
    share_payload = assert_ok_response(share_response)
    assert share_payload["data"] == {
        "device_uuid": device_uuid,
        "username": viewer_data["user"]["username"],
        "access_level": "viewer",
    }

    viewer_devices_response = await client.get("/api/v1/devices", headers=viewer_headers)
    viewer_devices = assert_ok_response(viewer_devices_response)["data"]
    assert len(viewer_devices) == 1
    assert viewer_devices[0]["uuid"] == device_uuid
    assert viewer_devices[0]["access_level"] == "viewer"
    assert viewer_devices[0]["owner_username"] == owner_data["user"]["username"]

    viewer_detail_response = await client.get(f"/api/v1/devices/{device_uuid}", headers=viewer_headers)
    viewer_detail = assert_ok_response(viewer_detail_response)["data"]
    assert viewer_detail["owner_username"] == owner_data["user"]["username"]

    viewer_share_response = await client.post(
        f"/api/v1/devices/{device_uuid}/share",
        headers=viewer_headers,
        json={"username": stranger_data["user"]["username"]},
    )
    assert viewer_share_response.status_code == 403, viewer_share_response.text

    viewer_update_config_response = await client.put(
        f"/api/v1/devices/{device_uuid}/config",
        headers=viewer_headers,
        json={"imu_freq": 120},
    )
    assert viewer_update_config_response.status_code == 403, viewer_update_config_response.text

    viewer_delete_response = await client.delete(f"/api/v1/devices/{device_uuid}", headers=viewer_headers)
    assert viewer_delete_response.status_code == 403, viewer_delete_response.text

    owner_delete_response = await client.delete(f"/api/v1/devices/{device_uuid}", headers=owner_headers)
    owner_delete_payload = assert_ok_response(owner_delete_response)
    assert owner_delete_payload["data"]["uuid"] == device_uuid

    owner_devices_response = await client.get("/api/v1/devices", headers=owner_headers)
    assert assert_ok_response(owner_devices_response)["data"] == []

    viewer_after_delete_response = await client.get(f"/api/v1/devices/{device_uuid}", headers=viewer_headers)
    assert viewer_after_delete_response.status_code == 404, viewer_after_delete_response.text
