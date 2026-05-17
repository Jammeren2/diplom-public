from __future__ import annotations

import zlib
from dataclasses import dataclass
from typing import Any
from uuid import UUID

from sqlalchemy import or_, select
from sqlalchemy.ext.asyncio import AsyncSession
from sqlalchemy.orm import selectinload

from app.config import settings
from app.core.exceptions import ApiException
from app.core.security import create_access_token
from app.database import utcnow
from app.models.device import Device, DeviceType, UserDeviceAccess
from app.models.history import AirSensorData, ImpactEvent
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
    DeviceTokenResponse,
)
from app.schemas.telemetry import ImpactEventRead, SensorDataRead

IMPACT_DEVICE_TYPE = "ImpactDetector"
AIR_DEVICE_TYPE = "AirQualityStation"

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
            device=self.serialize_device(device, access_level="owner"),
        )

    async def list_user_devices(self, session: AsyncSession, user: User) -> list[DeviceListItem]:
        stmt = (
            select(Device, UserDeviceAccess.access_level)
            .join(UserDeviceAccess, UserDeviceAccess.device_uuid == Device.uuid)
            .options(selectinload(Device.device_type))
            .where(UserDeviceAccess.user_uuid == user.uuid)
            .order_by(Device.last_seen.desc().nullslast(), Device.created_at.desc())
        )
        rows = (await session.execute(stmt)).all()
        return [self.serialize_device(device, access_level) for device, access_level in rows]

    async def get_device_detail(self, session: AsyncSession, user: User, device_uuid: UUID) -> DeviceDetail:
        device, access_level = await self._get_user_device(session, user, device_uuid)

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

        impacts = (await session.execute(impact_stmt)).scalars().all()
        sensor_data = (await session.execute(sensor_stmt)).scalars().all()

        serialized = self.serialize_device(device, access_level).model_dump()
        return DeviceDetail(
            **serialized,
            registration_payload=device.registration_payload,
            recent_impacts=[ImpactEventRead.model_validate(item) for item in impacts],
            recent_sensor_data=[SensorDataRead.model_validate(item) for item in sensor_data],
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
        device, _ = await self._get_user_device(session, user, device_uuid)
        new_values = payload.model_dump(exclude_none=True)

        allowed_keys = IMPACT_CONFIG_KEYS if device.device_type.name == IMPACT_DEVICE_TYPE else AIR_CONFIG_KEYS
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

    def serialize_device(self, device: Device, access_level: str) -> DeviceListItem:
        return DeviceListItem(
            uuid=device.uuid,
            name=device.name,
            device_type=device.device_type.name,
            hardware_hash=device.hardware_hash,
            access_level=access_level,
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

        return {
            "sample_interval_ms": 2000,
            "publish_interval_ms": 5000,
            "status_interval_ms": 10000,
            "mq_enabled_mask": 31,
            "battery_divider_ratio": 2.0,
            "battery_empty_voltage": 3.3,
            "battery_full_voltage": 4.2,
            "buzzer_enabled": False,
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


device_service = DeviceService()
