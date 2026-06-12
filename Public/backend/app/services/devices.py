from __future__ import annotations

import zlib
from dataclasses import dataclass
from datetime import datetime
from decimal import Decimal
from typing import Any
from uuid import UUID

from sqlalchemy import and_, func, or_, select
from sqlalchemy.ext.asyncio import AsyncSession
from sqlalchemy.orm import aliased, selectinload

from app.config import settings
from app.core.exceptions import ApiException
from app.core.security import create_access_token
from app.database import utcnow
from app.models.device import Device, DeviceType, UserDeviceAccess
from app.models.history import AirSensorData, ImpactEvent, LeakEvent, MotionPhoto
from app.models.user import User
from app.schemas.device import (
    DeviceAuthRequest,
    DeviceClaimRequest,
    DeviceClaimResponse,
    DeviceConfigResponse,
    DeviceConfigUpdateRequest,
    DeviceDetail,
    DeviceListItem,
    DeviceRegistrationPending,
    DeviceRegistrationSuccess,
    DeviceRegisterRequest,
    DeviceShareRequest,
    DeviceShareResponse,
    DeviceTokenResponse,
)
from app.schemas.telemetry import (
    ImpactEventRead,
    ImpactHistoryResponse,
    LeakEventRead,
    LeakHistoryResponse,
    MotionPhotoRead,
    PhotoHistoryResponse,
    SensorDataRead,
    SensorHistoryResponse,
)

IMPACT_DEVICE_TYPE = "ImpactDetector"
AIR_DEVICE_TYPE = "AirQualityStation"
MOTION_DEVICE_TYPE = "MotionCamera"
IR_DEVICE_TYPE = "IRController"
LEAK_DEVICE_TYPE = "WaterLeakSensor"

IMPACT_CONFIG_KEYS = {"imu_freq", "light_threshold_g", "strong_threshold_g", "buzzer_enabled"}
AIR_CONFIG_KEYS = {
    "sample_interval_ms",
    "publish_interval_ms",
    "status_interval_ms",
    "mq_enabled_mask",
    "battery_divider_ratio",
    "battery_empty_voltage",
    "battery_full_voltage",
    "buzzer_enabled",
    "alert_co2_enabled",
    "alert_co2_weak",
    "alert_co2_strong",
    "alert_temperature_enabled",
    "alert_temperature_weak",
    "alert_temperature_strong",
    "alert_humidity_enabled",
    "alert_humidity_weak",
    "alert_humidity_strong",
    "alert_pressure_enabled",
    "alert_pressure_weak",
    "alert_pressure_strong",
}
MOTION_CONFIG_KEYS = {
    "distance_sensitivity_cm",
    "measure_interval_ms",
    "jpeg_quality",
    "led_flash_enabled",
}
IR_CONFIG_KEYS = {
    "default_temp",
    "poll_interval_ms",
}
LEAK_CONFIG_KEYS = {
    "temp_min",
    "temp_max",
    "pressure_min",
    "pressure_max",
    "leak_adc_threshold",
    "sample_interval_ms",
    "buzzer_enabled",
}

CONFIG_KEYS_BY_TYPE = {
    IMPACT_DEVICE_TYPE: IMPACT_CONFIG_KEYS,
    AIR_DEVICE_TYPE: AIR_CONFIG_KEYS,
    MOTION_DEVICE_TYPE: MOTION_CONFIG_KEYS,
    IR_DEVICE_TYPE: IR_CONFIG_KEYS,
    LEAK_DEVICE_TYPE: LEAK_CONFIG_KEYS,
}


@dataclass(slots=True)
class _DeviceTokens:
    access_token: str
    access_expires_in: int


class DeviceService:
    async def register_device(
        self,
        session: AsyncSession,
        payload: DeviceRegisterRequest,
    ) -> DeviceRegistrationSuccess | DeviceRegistrationPending:
        registration_data = payload.model_dump(exclude_none=True)
        hardware_hash = self.normalize_hardware_hash(payload.hash)
        device_type = await self._get_device_type(session, payload.type)
        self._ensure_hardware_hash_matches_type(hardware_hash, device_type.name)

        stmt = (
            select(Device)
            .options(selectinload(Device.device_type))
            .where(Device.hardware_hash == hardware_hash)
        )
        device = (await session.execute(stmt)).scalar_one_or_none()
        if device is None:
            device = await self._get_manual_split_device(session, device_type, registration_data)
            if device is None:
                device = Device(
                    name=self._default_device_name(device_type.name, hardware_hash),
                    device_type=device_type,
                    hardware_hash=hardware_hash,
                    configuration=self.default_configuration(device_type.name),
                    registration_payload=registration_data,
                )
                session.add(device)
                await session.flush()
            else:
                device.hardware_hash = hardware_hash
                device.registration_payload = {**device.registration_payload, **registration_data}
                if not device.configuration:
                    device.configuration = self.default_configuration(device_type.name)
        else:
            if device.device_type.name != device_type.name:
                raise ApiException(
                    status_code=409,
                    message=(
                        "Hardware hash is already registered for another device type. "
                        "Update device firmware so each board uses a unique v2 hardware hash."
                    ),
                )
            device.device_type = device_type
            device.registration_payload = {**device.registration_payload, **registration_data}
            if not device.configuration:
                device.configuration = self.default_configuration(device_type.name)

        owner_access = await self._get_owner_access(session, device.uuid)
        if owner_access is None or not device.is_authorized:
            await session.commit()
            return DeviceRegistrationPending(uuid=device.uuid, claim_status="pending")

        tokens = await self._issue_device_tokens(device)
        await session.commit()
        return DeviceRegistrationSuccess(
            uuid=device.uuid,
            access_token=tokens.access_token,
            access_expires_in=tokens.access_expires_in,
        )

    async def authenticate_device(
        self,
        session: AsyncSession,
        payload: DeviceAuthRequest,
    ) -> DeviceTokenResponse:
        stmt = (
            select(Device)
            .options(selectinload(Device.device_type))
            .where(Device.uuid == payload.device_uuid)
        )
        device = (await session.execute(stmt)).scalar_one_or_none()
        if device is None:
            raise ApiException(status_code=404, message="Device not found")
        if not device.is_authorized:
            raise ApiException(status_code=403, message="Device is not claimed yet")

        current_hash = self.normalize_hardware_hash(payload.hardware_hash)
        if current_hash != device.hardware_hash:
            raise ApiException(status_code=409, message="Hardware hash does not match this device")

        if payload.next_hardware_hash is not None:
            new_hash = self.normalize_hardware_hash(payload.next_hardware_hash)
            if new_hash != device.hardware_hash:
                self._ensure_hardware_hash_matches_type(new_hash, device.device_type.name)
                await self._ensure_hardware_hash_available(session, new_hash, exclude_uuid=device.uuid)
                device.hardware_hash = new_hash
        if payload.claim_hash is not None:
            claim_hash = self.normalize_hardware_hash(payload.claim_hash)
            device.registration_payload = {**device.registration_payload, "claim_hash": claim_hash}

        device.last_seen = utcnow()
        tokens = await self._issue_device_tokens(device)
        await session.commit()

        return DeviceTokenResponse(
            device_uuid=device.uuid,
            access_token=tokens.access_token,
            access_expires_in=tokens.access_expires_in,
        )

    async def claim_device(
        self,
        session: AsyncSession,
        user: User,
        payload: DeviceClaimRequest,
    ) -> DeviceClaimResponse:
        claim_hash = self.compute_hardware_hash(payload.ssid or "", payload.password_length or 0)
        match_condition = or_(
            Device.registration_payload["claim_hash"].as_string() == claim_hash,
            Device.hardware_hash == claim_hash,
        )

        stmt = (
            select(Device)
            .options(selectinload(Device.device_type), selectinload(Device.access_entries))
            .where(match_condition)
            .order_by(Device.is_authorized.asc(), Device.created_at.asc())
        )
        devices = (await session.execute(stmt)).scalars().all()
        if not devices:
            raise ApiException(status_code=404, message="Device with this claim data was not found")

        device = None
        for candidate in devices:
            owner_access = next((item for item in candidate.access_entries if item.access_level == "owner"), None)
            if owner_access is None or owner_access.user_uuid == user.uuid:
                device = candidate
                break

        if device is None:
            raise ApiException(status_code=409, message="Device is already claimed by another user")

        owner_access = next((item for item in device.access_entries if item.access_level == "owner"), None)
        if owner_access is not None and owner_access.user_uuid != user.uuid:
            raise ApiException(status_code=409, message="Device is already claimed by another user")

        user_access = next((item for item in device.access_entries if item.user_uuid == user.uuid), None)
        if user_access is None:
            session.add(
                UserDeviceAccess(
                    user_uuid=user.uuid,
                    device_uuid=device.uuid,
                    access_level="owner",
                )
            )
        else:
            user_access.access_level = "owner"

        if payload.device_name is not None:
            device.name = payload.device_name.strip()
        device.is_authorized = True
        if not device.configuration:
            device.configuration = self.default_configuration(device.device_type.name)

        await session.commit()
        await session.refresh(device, ["device_type"])

        return DeviceClaimResponse(
            device=self.serialize_device(device, access_level="owner", owner_username=user.username),
        )

    async def list_user_devices(self, session: AsyncSession, user: User) -> list[DeviceListItem]:
        owner_access = aliased(UserDeviceAccess)
        owner_user = aliased(User)
        stmt = (
            select(Device, UserDeviceAccess.access_level, owner_user.username)
            .join(UserDeviceAccess, UserDeviceAccess.device_uuid == Device.uuid)
            .outerjoin(
                owner_access,
                and_(
                    owner_access.device_uuid == Device.uuid,
                    owner_access.access_level == "owner",
                ),
            )
            .outerjoin(owner_user, owner_user.uuid == owner_access.user_uuid)
            .options(selectinload(Device.device_type))
            .where(UserDeviceAccess.user_uuid == user.uuid)
            .order_by(Device.last_seen.desc().nullslast(), Device.created_at.desc())
        )
        rows = (await session.execute(stmt)).all()
        return [
            self.serialize_device(device, access_level, owner_username=owner_username)
            for device, access_level, owner_username in rows
        ]

    async def get_device_detail(self, session: AsyncSession, user: User, device_uuid: UUID) -> DeviceDetail:
        device, access_level, owner_username = await self._get_user_device_with_owner(session, user, device_uuid)

        impact_stmt = (
            select(ImpactEvent)
            .where(ImpactEvent.device_uuid == device_uuid)
            .order_by(ImpactEvent.timestamp.desc())
            .limit(20)
        )
        sensor_stmt = (
            select(AirSensorData)
            .where(AirSensorData.device_uuid == device_uuid)
            .order_by(AirSensorData.timestamp.desc())
            .limit(20)
        )
        photo_stmt = (
            select(MotionPhoto)
            .where(MotionPhoto.device_uuid == device_uuid)
            .order_by(MotionPhoto.timestamp.desc())
            .limit(20)
        )
        leak_stmt = (
            select(LeakEvent)
            .where(LeakEvent.device_uuid == device_uuid)
            .order_by(LeakEvent.timestamp.desc())
            .limit(20)
        )

        impacts = (await session.execute(impact_stmt)).scalars().all()
        sensor_data = (await session.execute(sensor_stmt)).scalars().all()
        photos = (await session.execute(photo_stmt)).scalars().all()
        leak_events = (await session.execute(leak_stmt)).scalars().all()

        serialized = self.serialize_device(device, access_level, owner_username=owner_username).model_dump()
        return DeviceDetail(
            **serialized,
            registration_payload=device.registration_payload,
            recent_impacts=[ImpactEventRead.model_validate(item) for item in impacts],
            recent_sensor_data=[SensorDataRead.model_validate(item) for item in sensor_data],
            recent_photos=[MotionPhotoRead.model_validate(item) for item in photos],
            recent_leak_events=[LeakEventRead.model_validate(item) for item in leak_events],
        )

    async def get_device_config_for_user(self, session: AsyncSession, user: User, device_uuid: UUID) -> DeviceConfigResponse:
        device, _ = await self._get_user_device(session, user, device_uuid)
        return self.serialize_config(device)

    async def update_device_config(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        payload: DeviceConfigUpdateRequest,
    ) -> DeviceConfigResponse:
        device = await self._get_owned_device(session, user, device_uuid)
        new_values = payload.model_dump(exclude_none=True)

        allowed_keys = CONFIG_KEYS_BY_TYPE.get(device.device_type.name, AIR_CONFIG_KEYS)
        unsupported = [key for key in new_values if key not in allowed_keys]
        if unsupported:
            raise ApiException(
                status_code=400,
                message="Configuration payload contains unsupported keys for this device type",
                data={"unsupported_keys": unsupported},
            )

        device.configuration = new_values
        await session.commit()

        return self.serialize_config(device)

    async def share_device(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        payload: DeviceShareRequest,
    ) -> DeviceShareResponse:
        device = await self._get_owned_device(session, user, device_uuid)
        username = payload.username.strip()

        target_user = (
            await session.execute(select(User).where(User.username == username))
        ).scalar_one_or_none()
        if target_user is None:
            raise ApiException(status_code=404, message="User with this login was not found")
        if target_user.uuid == user.uuid:
            raise ApiException(status_code=400, message="Device owner already has access")

        existing_access = (
            await session.execute(
                select(UserDeviceAccess).where(
                    UserDeviceAccess.user_uuid == target_user.uuid,
                    UserDeviceAccess.device_uuid == device.uuid,
                )
            )
        ).scalar_one_or_none()
        if existing_access is None:
            session.add(
                UserDeviceAccess(
                    user_uuid=target_user.uuid,
                    device_uuid=device.uuid,
                    access_level="viewer",
                )
            )
        elif existing_access.access_level == "owner":
            raise ApiException(status_code=409, message="Target user is already the device owner")
        else:
            existing_access.access_level = "viewer"

        await session.commit()
        return DeviceShareResponse(device_uuid=device.uuid, username=target_user.username)

    async def delete_owned_device(self, session: AsyncSession, user: User, device_uuid: UUID) -> None:
        device = await self._get_owned_device(session, user, device_uuid)
        await session.delete(device)
        await session.commit()

    async def list_impact_history(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        limit: int,
    ) -> list[ImpactEventRead]:
        await self._get_user_device(session, user, device_uuid)
        stmt = (
            select(ImpactEvent)
            .where(ImpactEvent.device_uuid == device_uuid)
            .order_by(ImpactEvent.timestamp.desc())
            .limit(limit)
        )
        rows = (await session.execute(stmt)).scalars().all()
        return [ImpactEventRead.model_validate(item) for item in rows]

    async def list_sensor_history(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        limit: int,
    ) -> list[SensorDataRead]:
        await self._get_user_device(session, user, device_uuid)
        stmt = (
            select(AirSensorData)
            .where(AirSensorData.device_uuid == device_uuid)
            .order_by(AirSensorData.timestamp.desc())
            .limit(limit)
        )
        rows = (await session.execute(stmt)).scalars().all()
        return [SensorDataRead.model_validate(item) for item in rows]

    async def list_filtered_impact_history(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        *,
        start_at: datetime | None,
        end_at: datetime | None,
        limit: int,
        offset: int,
        order: str,
        severity: str | None,
        min_acceleration: Decimal | None,
        max_acceleration: Decimal | None,
        min_vbat: Decimal | None,
        max_vbat: Decimal | None,
    ) -> ImpactHistoryResponse:
        await self._get_user_device(session, user, device_uuid)
        filters = [ImpactEvent.device_uuid == device_uuid]
        filters.extend(self._timestamp_filters(ImpactEvent.timestamp, start_at, end_at))
        if severity is not None:
            filters.append(ImpactEvent.severity == severity)
        if min_acceleration is not None:
            filters.append(ImpactEvent.acceleration >= min_acceleration)
        if max_acceleration is not None:
            filters.append(ImpactEvent.acceleration <= max_acceleration)
        if min_vbat is not None:
            filters.append(ImpactEvent.vbat >= min_vbat)
        if max_vbat is not None:
            filters.append(ImpactEvent.vbat <= max_vbat)

        total_available, available_from, available_to = await self._history_totals(
            session,
            ImpactEvent,
            ImpactEvent.timestamp,
            device_uuid,
        )
        total = await self._filtered_count(session, ImpactEvent, filters)
        rows, downsampled = await self._load_dashboard_history_rows(
            session,
            ImpactEvent,
            ImpactEvent.timestamp,
            filters,
            total=total,
            limit=limit,
            offset=offset,
            order=order,
        )

        return ImpactHistoryResponse(
            items=[ImpactEventRead.model_validate(item) for item in rows],
            total=total,
            total_available=total_available,
            limit=limit,
            offset=offset,
            has_more=False if downsampled else offset + len(rows) < total,
            available_from=available_from,
            available_to=available_to,
        )

    async def list_filtered_sensor_history(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        *,
        start_at: datetime | None,
        end_at: datetime | None,
        limit: int,
        offset: int,
        order: str,
        min_temperature: Decimal | None,
        max_temperature: Decimal | None,
        min_humidity: Decimal | None,
        max_humidity: Decimal | None,
        min_pressure: Decimal | None,
        max_pressure: Decimal | None,
        min_co2_ppm: int | None,
        max_co2_ppm: int | None,
        min_vbat: Decimal | None,
        max_vbat: Decimal | None,
        min_rssi: int | None,
        max_rssi: int | None,
    ) -> SensorHistoryResponse:
        await self._get_user_device(session, user, device_uuid)
        filters = [AirSensorData.device_uuid == device_uuid]
        filters.extend(self._timestamp_filters(AirSensorData.timestamp, start_at, end_at))
        self._append_numeric_range(filters, AirSensorData.temperature, min_temperature, max_temperature)
        self._append_numeric_range(filters, AirSensorData.humidity, min_humidity, max_humidity)
        self._append_numeric_range(filters, AirSensorData.pressure, min_pressure, max_pressure)
        self._append_numeric_range(filters, AirSensorData.co2_ppm, min_co2_ppm, max_co2_ppm)
        self._append_numeric_range(filters, AirSensorData.vbat, min_vbat, max_vbat)
        self._append_numeric_range(filters, AirSensorData.rssi, min_rssi, max_rssi)

        total_available, available_from, available_to = await self._history_totals(
            session,
            AirSensorData,
            AirSensorData.timestamp,
            device_uuid,
        )
        total = await self._filtered_count(session, AirSensorData, filters)
        rows, downsampled = await self._load_dashboard_history_rows(
            session,
            AirSensorData,
            AirSensorData.timestamp,
            filters,
            total=total,
            limit=limit,
            offset=offset,
            order=order,
        )

        return SensorHistoryResponse(
            items=[SensorDataRead.model_validate(item) for item in rows],
            total=total,
            total_available=total_available,
            limit=limit,
            offset=offset,
            has_more=False if downsampled else offset + len(rows) < total,
            available_from=available_from,
            available_to=available_to,
        )

    async def list_filtered_leak_history(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        *,
        start_at: datetime | None,
        end_at: datetime | None,
        limit: int,
        offset: int,
        order: str,
        event_type: str | None,
    ) -> LeakHistoryResponse:
        await self._get_user_device(session, user, device_uuid)
        filters = [LeakEvent.device_uuid == device_uuid]
        filters.extend(self._timestamp_filters(LeakEvent.timestamp, start_at, end_at))
        if event_type is not None:
            filters.append(LeakEvent.event_type == event_type)

        total_available, available_from, available_to = await self._history_totals(
            session,
            LeakEvent,
            LeakEvent.timestamp,
            device_uuid,
        )
        total = await self._filtered_count(session, LeakEvent, filters)
        rows, downsampled = await self._load_dashboard_history_rows(
            session,
            LeakEvent,
            LeakEvent.timestamp,
            filters,
            total=total,
            limit=limit,
            offset=offset,
            order=order,
        )

        return LeakHistoryResponse(
            items=[LeakEventRead.model_validate(item) for item in rows],
            total=total,
            total_available=total_available,
            limit=limit,
            offset=offset,
            has_more=False if downsampled else offset + len(rows) < total,
            available_from=available_from,
            available_to=available_to,
        )

    async def list_filtered_photo_history(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        *,
        start_at: datetime | None,
        end_at: datetime | None,
        limit: int,
        offset: int,
        order: str,
        trigger: str | None,
    ) -> PhotoHistoryResponse:
        await self._get_user_device(session, user, device_uuid)
        filters = [MotionPhoto.device_uuid == device_uuid]
        filters.extend(self._timestamp_filters(MotionPhoto.timestamp, start_at, end_at))
        if trigger is not None:
            filters.append(MotionPhoto.trigger == trigger)

        total_available, available_from, available_to = await self._history_totals(
            session,
            MotionPhoto,
            MotionPhoto.timestamp,
            device_uuid,
        )
        total = await self._filtered_count(session, MotionPhoto, filters)
        rows, downsampled = await self._load_dashboard_history_rows(
            session,
            MotionPhoto,
            MotionPhoto.timestamp,
            filters,
            total=total,
            limit=limit,
            offset=offset,
            order=order,
        )

        return PhotoHistoryResponse(
            items=[MotionPhotoRead.model_validate(item) for item in rows],
            total=total,
            total_available=total_available,
            limit=limit,
            offset=offset,
            has_more=False if downsampled else offset + len(rows) < total,
            available_from=available_from,
            available_to=available_to,
        )

    def serialize_device(self, device: Device, access_level: str, owner_username: str | None) -> DeviceListItem:
        return DeviceListItem(
            uuid=device.uuid,
            name=device.name,
            device_type=device.device_type.name,
            hardware_hash=device.hardware_hash,
            access_level=access_level,
            owner_username=owner_username,
            is_authorized=device.is_authorized,
            battery_level=device.battery_level,
            last_seen=device.last_seen,
            created_at=device.created_at,
            configuration=device.configuration,
            last_status_payload=device.last_status_payload,
        )

    def serialize_config(self, device: Device) -> DeviceConfigResponse:
        return DeviceConfigResponse(
            device_uuid=device.uuid,
            device_type=device.device_type.name,
            configuration=device.configuration,
        )

    def compute_hardware_hash(self, ssid: str, password_length: int) -> str:
        seed = f"{ssid}{password_length}"
        return str(zlib.crc32(seed.encode("utf-8")) & 0xFFFFFFFF)

    def normalize_hardware_hash(self, value: int | str | None) -> str:
        if value is None:
            raise ApiException(status_code=400, message="hardware_hash is required for this operation")
        normalized = str(value).strip()
        if not normalized:
            raise ApiException(status_code=400, message="hardware_hash must not be empty")
        if len(normalized) > 128:
            raise ApiException(status_code=400, message="hardware_hash is too long")
        return normalized

    def default_configuration(self, device_type_name: str) -> dict[str, Any]:
        if device_type_name == IMPACT_DEVICE_TYPE:
            return {
                "imu_freq": 100,
                "light_threshold_g": 1.25,
                "strong_threshold_g": 3.0,
                "buzzer_enabled": True,
            }

        if device_type_name == MOTION_DEVICE_TYPE:
            return {
                "distance_sensitivity_cm": 15.0,
                "measure_interval_ms": 500,
                "jpeg_quality": 10,
                "led_flash_enabled": True,
            }

        if device_type_name == IR_DEVICE_TYPE:
            return {
                "default_temp": 18,
                "poll_interval_ms": 3000,
            }

        if device_type_name == LEAK_DEVICE_TYPE:
            return {
                "temp_min": 18.0,
                "temp_max": 30.0,
                "pressure_min": 700.0,
                "pressure_max": 800.0,
                "leak_adc_threshold": 100,
                "sample_interval_ms": 5000,
                "buzzer_enabled": True,
            }

        return {
            "sample_interval_ms": 2000,
            "publish_interval_ms": 5000,
            "status_interval_ms": 10000,
            "mq_enabled_mask": 31,
            "battery_divider_ratio": 2.0,
            "battery_empty_voltage": 3.3,
            "battery_full_voltage": 4.2,
            "buzzer_enabled": False,
            "alert_co2_enabled": True,
            "alert_co2_weak": 1500,
            "alert_co2_strong": 2000,
            "alert_temperature_enabled": False,
            "alert_temperature_weak": 30.0,
            "alert_temperature_strong": 35.0,
            "alert_humidity_enabled": False,
            "alert_humidity_weak": 70.0,
            "alert_humidity_strong": 85.0,
            "alert_pressure_enabled": False,
            "alert_pressure_weak": 1030.0,
            "alert_pressure_strong": 1050.0,
        }

    def _default_device_name(self, device_type_name: str, hardware_hash: str) -> str:
        suffix = hardware_hash[-6:] if len(hardware_hash) >= 6 else hardware_hash
        return f"{device_type_name}-{suffix}"

    async def _get_device_type(self, session: AsyncSession, type_name: str) -> DeviceType:
        stmt = select(DeviceType).where(DeviceType.name == type_name)
        device_type = (await session.execute(stmt)).scalar_one_or_none()
        if device_type is None:
            raise ApiException(
                status_code=400,
                message="Unknown device type",
                data={"device_type": type_name},
            )
        return device_type

    async def _get_owner_access(self, session: AsyncSession, device_uuid: UUID) -> UserDeviceAccess | None:
        stmt = select(UserDeviceAccess).where(
            UserDeviceAccess.device_uuid == device_uuid,
            UserDeviceAccess.access_level == "owner",
        )
        return (await session.execute(stmt)).scalar_one_or_none()

    async def _get_manual_split_device(
        self,
        session: AsyncSession,
        device_type: DeviceType,
        registration_data: dict[str, Any],
    ) -> Device | None:
        claim_hash = registration_data.get("claim_hash")
        if claim_hash is None:
            return None

        normalized_claim_hash = self.normalize_hardware_hash(claim_hash)
        stmt = (
            select(Device)
            .options(selectinload(Device.device_type))
            .where(
                Device.type_id == device_type.id,
                Device.hardware_hash.like("manual-split:%"),
                Device.registration_payload["claim_hash"].as_string() == normalized_claim_hash,
            )
            .order_by(Device.created_at.asc())
            .limit(2)
        )
        matches = (await session.execute(stmt)).scalars().all()
        if len(matches) == 1:
            return matches[0]
        return None

    async def _issue_device_tokens(self, device: Device) -> _DeviceTokens:
        access_token = create_access_token(
            subject=str(device.uuid),
            scope="device",
            expires_minutes=settings.device_access_token_expire_minutes,
            extra_claims={"device_type": device.device_type.name},
        )

        return _DeviceTokens(
            access_token=access_token,
            access_expires_in=settings.device_access_token_expire_minutes * 60,
        )

    async def _ensure_hardware_hash_available(
        self,
        session: AsyncSession,
        hardware_hash: str,
        *,
        exclude_uuid: UUID | None = None,
    ) -> None:
        stmt = select(Device.uuid).where(Device.hardware_hash == hardware_hash)
        existing_uuid = (await session.execute(stmt)).scalar_one_or_none()
        if existing_uuid is not None and existing_uuid != exclude_uuid:
            raise ApiException(status_code=409, message="Hardware hash is already bound to another device")

    def _ensure_hardware_hash_matches_type(self, hardware_hash: str, device_type_name: str) -> None:
        parts = hardware_hash.split(":", 2)
        if len(parts) < 3 or parts[0] != "v2":
            return
        if parts[1] != device_type_name:
            raise ApiException(status_code=409, message="Hardware hash belongs to another device type")

    async def _get_owned_device(self, session: AsyncSession, user: User, device_uuid: UUID) -> Device:
        stmt = (
            select(Device)
            .join(UserDeviceAccess, UserDeviceAccess.device_uuid == Device.uuid)
            .options(selectinload(Device.device_type))
            .where(
                Device.uuid == device_uuid,
                UserDeviceAccess.user_uuid == user.uuid,
                UserDeviceAccess.access_level == "owner",
            )
        )
        device = (await session.execute(stmt)).scalar_one_or_none()
        if device is not None:
            return device

        access_level = await session.scalar(
            select(UserDeviceAccess.access_level).where(
                UserDeviceAccess.device_uuid == device_uuid,
                UserDeviceAccess.user_uuid == user.uuid,
            )
        )
        if access_level is not None:
            raise ApiException(status_code=403, message="Only device owner can perform this operation")
        raise ApiException(status_code=404, message="Device not found or access denied")

    async def _get_user_device_with_owner(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
    ) -> tuple[Device, str, str | None]:
        current_access = aliased(UserDeviceAccess)
        owner_access = aliased(UserDeviceAccess)
        owner_user = aliased(User)
        stmt = (
            select(Device, current_access.access_level, owner_user.username)
            .join(current_access, current_access.device_uuid == Device.uuid)
            .outerjoin(
                owner_access,
                and_(
                    owner_access.device_uuid == Device.uuid,
                    owner_access.access_level == "owner",
                ),
            )
            .outerjoin(owner_user, owner_user.uuid == owner_access.user_uuid)
            .options(selectinload(Device.device_type))
            .where(
                Device.uuid == device_uuid,
                current_access.user_uuid == user.uuid,
            )
        )
        row = (await session.execute(stmt)).one_or_none()
        if row is None:
            raise ApiException(status_code=404, message="Device not found or access denied")
        return row[0], row[1], row[2]

    async def _get_user_device(self, session: AsyncSession, user: User, device_uuid: UUID) -> tuple[Device, str]:
        stmt = (
            select(Device, UserDeviceAccess.access_level)
            .join(UserDeviceAccess, UserDeviceAccess.device_uuid == Device.uuid)
            .options(selectinload(Device.device_type))
            .where(
                Device.uuid == device_uuid,
                UserDeviceAccess.user_uuid == user.uuid,
            )
        )
        row = (await session.execute(stmt)).one_or_none()
        if row is None:
            raise ApiException(status_code=404, message="Device not found or access denied")
        return row[0], row[1]

    def _timestamp_filters(self, column: Any, start_at: datetime | None, end_at: datetime | None) -> list[Any]:
        filters: list[Any] = []
        if start_at is not None:
            filters.append(column >= start_at)
        if end_at is not None:
            filters.append(column <= end_at)
        return filters

    def _append_numeric_range(
        self,
        filters: list[Any],
        column: Any,
        minimum: Decimal | int | None,
        maximum: Decimal | int | None,
    ) -> None:
        if minimum is not None:
            filters.append(column >= minimum)
        if maximum is not None:
            filters.append(column <= maximum)

    async def _filtered_count(self, session: AsyncSession, model: Any, filters: list[Any]) -> int:
        return int(await session.scalar(select(func.count()).select_from(model).where(*filters)) or 0)

    async def _history_totals(
        self,
        session: AsyncSession,
        model: Any,
        timestamp_column: Any,
        device_uuid: UUID,
    ) -> tuple[int, datetime | None, datetime | None]:
        row = (
            await session.execute(
                select(func.count(), func.min(timestamp_column), func.max(timestamp_column))
                .select_from(model)
                .where(model.device_uuid == device_uuid)
            )
        ).one()
        return int(row[0] or 0), row[1], row[2]

    async def _load_dashboard_history_rows(
        self,
        session: AsyncSession,
        model: Any,
        timestamp_column: Any,
        filters: list[Any],
        *,
        total: int,
        limit: int,
        offset: int,
        order: str,
    ) -> tuple[list[Any], bool]:
        order_by = timestamp_column.asc() if order == "asc" else timestamp_column.desc()
        id_order_by = model.id.asc() if order == "asc" else model.id.desc()
        if not self._should_downsample_dashboard_history(total, limit, offset):
            rows = (
                await session.execute(
                    select(model)
                    .where(*filters)
                    .order_by(order_by, id_order_by)
                    .offset(offset)
                    .limit(limit)
                )
            ).scalars().all()
            return list(rows), False

        ranked = (
            select(
                model.id.label("sample_id"),
                func.row_number().over(order_by=(timestamp_column.asc(), model.id.asc())).label("sample_row"),
            )
            .where(*filters)
            .subquery()
        )
        bucketed = (
            select(
                ranked.c.sample_id,
                ranked.c.sample_row,
                func.floor(((ranked.c.sample_row - 1) * limit) / float(total)).label("sample_bucket"),
            )
            .subquery()
        )
        representative_rows = (
            select(func.max(bucketed.c.sample_row).label("sample_row"))
            .group_by(bucketed.c.sample_bucket)
            .subquery()
        )
        sample_ids = (
            select(bucketed.c.sample_id)
            .join(representative_rows, bucketed.c.sample_row == representative_rows.c.sample_row)
            .subquery()
        )
        rows = (
            await session.execute(
                select(model)
                .where(model.id.in_(select(sample_ids.c.sample_id)))
                .order_by(order_by, id_order_by)
            )
        ).scalars().all()
        return list(rows), True

    def _should_downsample_dashboard_history(self, total: int, limit: int, offset: int) -> bool:
        return offset == 0 and limit >= 1000 and total > limit


device_service = DeviceService()
