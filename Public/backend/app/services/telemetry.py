from __future__ import annotations

import logging
import os
import re
from decimal import Decimal
from uuid import uuid4

from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession

from app.config import settings
from app.database import utcnow
from app.models.device import Device, UserDeviceAccess
from app.models.history import AirSensorData, ImpactEvent, LeakEvent, MotionPhoto
from app.schemas.telemetry import (
    AirSensorDataRequest,
    AirStatusRequest,
    ImpactEventRequest,
    ImpactStatusRequest,
    LeakEventRequest,
    LeakStatusRequest,
    MotionDistanceRequest,
    PhotoAccepted,
    TelemetryAccepted,
)
from app.services.control import control_service
from app.services.topology import topology_service
from app.services.ws_manager import user_ws_manager
from app.utils.storage import ensure_directory

logger = logging.getLogger(__name__)

_MIME_EXTENSIONS = {
    "image/jpeg": ".jpg",
    "image/jpg": ".jpg",
    "image/png": ".png",
    "image/webp": ".webp",
}

# AirQualityStation threshold alerts: per-metric defaults used when the device
# configuration does not override them. Only CO2 alerts are on by default.
_AIR_ALERT_DEFAULTS: dict[str, dict[str, float | bool]] = {
    "co2": {"enabled": True, "weak": 1500, "strong": 2000},
    "temperature": {"enabled": False, "weak": 30.0, "strong": 35.0},
    "humidity": {"enabled": False, "weak": 70.0, "strong": 85.0},
    "pressure": {"enabled": False, "weak": 1030.0, "strong": 1050.0},
}

_AIR_ALERT_LABELS = {
    "co2": ("CO2", " ppm"),
    "temperature": ("Температура", " °C"),
    "humidity": ("Влажность", "%"),
    "pressure": ("Давление", " гПа"),
}

_AIR_ALERT_SEVERITY_RANK = {"weak": 1, "strong": 2}

# Same-severity alerts for one metric are repeated at most this often, so a
# device publishing every few seconds does not flood the dashboard with toasts.
_AIR_ALERT_REPEAT_SECONDS = 300


class TelemetryService:
    def __init__(self) -> None:
        # (device_uuid, metric) -> (severity, broadcast time) of the last sent alert.
        self._air_alert_states: dict[tuple, tuple] = {}

    async def record_impact_status(
        self,
        session: AsyncSession,
        device: Device,
        payload: ImpactStatusRequest,
    ) -> TelemetryAccepted:
        return await self._record_status(
            session,
            device,
            message=payload.message,
            status=payload.status,
            data=payload.data.model_dump(exclude_none=True),
            battery_voltage=payload.data.vbat,
        )

    async def record_impact_event(
        self,
        session: AsyncSession,
        device: Device,
        payload: ImpactEventRequest,
    ) -> TelemetryAccepted:
        recorded_at = utcnow()
        data = payload.data.model_dump(exclude_none=True)

        session.add(
            ImpactEvent(
                device_uuid=device.uuid,
                timestamp=recorded_at,
                acceleration=self._to_decimal(payload.data.accel, fallback="0"),
                severity=payload.data.level,
                vbat=self._to_decimal(payload.data.vbat),
                payload={
                    "message": payload.message,
                    "status": payload.status,
                    "data": data,
                },
            )
        )

        device.last_seen = recorded_at
        if payload.data.vbat is not None:
            device.battery_level = self._to_decimal(payload.data.vbat)
        device.last_status_payload = {
            "message": payload.message,
            "status": payload.status,
            "data": data,
        }

        await session.commit()
        await control_service.dispatch_alarm(session, device, "impact")

        accel = float(payload.data.accel) if payload.data.accel is not None else None
        is_strong = payload.data.level == "strong"
        description = f"{'Сильный' if is_strong else 'Лёгкий'} удар"
        if accel is not None:
            description += f" {accel:g} g"
        await self._broadcast_alert(
            session,
            device,
            kind="impact",
            severity=payload.data.level,
            description=description,
            recorded_at=recorded_at,
            extra={"acceleration": accel},
        )
        return TelemetryAccepted(device_uuid=device.uuid, recorded_at=recorded_at)

    async def _broadcast_alert(
        self,
        session: AsyncSession,
        device: Device,
        *,
        kind: str,
        severity: str,
        description: str,
        recorded_at,
        extra: dict | None = None,
    ) -> None:
        """Push an instant alert to every browser of a user who can see the device.

        Enriched with the device's placement (object / room / position on the plan)
        so the dashboard can show *where* and *which* device triggered.
        """
        user_uuids = (
            await session.execute(
                select(UserDeviceAccess.user_uuid).where(UserDeviceAccess.device_uuid == device.uuid)
            )
        ).scalars().all()
        if not user_uuids:
            return

        try:
            location = await topology_service.describe_device_location(session, device.uuid)
        except Exception as exc:  # noqa: BLE001 - location is optional context
            logger.warning("Failed to resolve location for device %s: %s", device.uuid, exc)
            location = None

        message = {
            "type": "alert",
            "kind": kind,
            "severity": severity,
            "device_uuid": str(device.uuid),
            "device_name": device.name,
            "description": description,
            "location": location,
            "at": recorded_at.isoformat(),
            **(extra or {}),
        }
        try:
            await user_ws_manager.broadcast_all(user_uuids, message)
        except Exception as exc:  # noqa: BLE001 - notification is best-effort, never fail the request
            logger.warning("Failed to broadcast %s alert for device %s: %s", kind, device.uuid, exc)

    async def record_air_data(
        self,
        session: AsyncSession,
        device: Device,
        payload: AirSensorDataRequest,
    ) -> TelemetryAccepted:
        recorded_at = utcnow()
        data = payload.data.model_dump(exclude_none=True)

        session.add(
            AirSensorData(
                device_uuid=device.uuid,
                timestamp=recorded_at,
                temperature=self._to_decimal(payload.data.temp_c),
                humidity=self._to_decimal(payload.data.humidity_pct),
                pressure=self._to_decimal(payload.data.pressure_hpa),
                co2_ppm=payload.data.co2_ppm,
                vbat=self._to_decimal(payload.data.battery_v),
                rssi=payload.data.rssi,
                payload={
                    "message": payload.message,
                    "status": payload.status,
                    "data": data,
                },
            )
        )

        device.last_seen = recorded_at
        if payload.data.battery_v is not None:
            device.battery_level = self._to_decimal(payload.data.battery_v)

        await session.commit()
        await self._check_air_thresholds(session, device, payload, recorded_at)
        return TelemetryAccepted(device_uuid=device.uuid, recorded_at=recorded_at)

    async def _check_air_thresholds(
        self,
        session: AsyncSession,
        device: Device,
        payload: AirSensorDataRequest,
        recorded_at,
    ) -> None:
        """Compare the published measurements with the configured weak/strong
        thresholds and broadcast an "air" alert when a threshold is exceeded.

        Escalation (weak → strong) is reported immediately; an alert of the same
        or lower severity is repeated only after a cooldown.
        """
        config = device.configuration or {}
        readings = {
            "co2": payload.data.co2_ppm,
            "temperature": payload.data.temp_c,
            "humidity": payload.data.humidity_pct,
            "pressure": payload.data.pressure_hpa,
        }

        for metric, defaults in _AIR_ALERT_DEFAULTS.items():
            state_key = (device.uuid, metric)
            if not bool(config.get(f"alert_{metric}_enabled", defaults["enabled"])):
                self._air_alert_states.pop(state_key, None)
                continue

            value = self._to_float(readings[metric])
            if value is None:
                continue

            weak = self._to_float(config.get(f"alert_{metric}_weak", defaults["weak"]))
            strong = self._to_float(config.get(f"alert_{metric}_strong", defaults["strong"]))

            if strong is not None and value >= strong:
                severity, threshold = "strong", strong
            elif weak is not None and value >= weak:
                severity, threshold = "weak", weak
            else:
                continue

            previous = self._air_alert_states.get(state_key)
            if previous is not None:
                previous_severity, previous_at = previous
                escalated = (
                    _AIR_ALERT_SEVERITY_RANK[severity] > _AIR_ALERT_SEVERITY_RANK.get(previous_severity, 0)
                )
                cooled_down = (recorded_at - previous_at).total_seconds() >= _AIR_ALERT_REPEAT_SECONDS
                if not escalated and not cooled_down:
                    continue

            self._air_alert_states[state_key] = (severity, recorded_at)
            label, unit = _AIR_ALERT_LABELS[metric]
            description = f"{label} выше порога: {value:g}{unit} (порог {threshold:g}{unit})"
            await self._broadcast_alert(
                session,
                device,
                kind="air",
                severity=severity,
                description=description,
                recorded_at=recorded_at,
                extra={"metric": metric, "value": value, "threshold": threshold},
            )

    @staticmethod
    def _to_float(value) -> float | None:
        if value is None:
            return None
        try:
            numeric = float(value)
        except (TypeError, ValueError):
            return None
        return numeric

    async def record_air_status(
        self,
        session: AsyncSession,
        device: Device,
        payload: AirStatusRequest,
    ) -> TelemetryAccepted:
        return await self._record_status(
            session,
            device,
            message=payload.message,
            status=payload.status,
            data=payload.data.model_dump(exclude_none=True),
            battery_voltage=payload.data.vbat,
        )

    # ── MotionCamera ──────────────────────────────────────────────────────────
    async def record_motion_photo(
        self,
        session: AsyncSession,
        device: Device,
        *,
        image_bytes: bytes,
        content_type: str | None,
        original_filename: str | None,
        distance_cm: float | None,
        baseline_cm: float | None,
        trigger: str,
        stored_on_sd: bool,
        extra: dict | None = None,
    ) -> PhotoAccepted:
        recorded_at = utcnow()
        mime = (content_type or "image/jpeg").split(";")[0].strip().lower()
        relative_path, absolute_path, filename = self._build_photo_path(device.uuid, mime)

        ensure_directory(os.path.dirname(absolute_path))
        with open(absolute_path, "wb") as handle:
            handle.write(image_bytes)

        photo = MotionPhoto(
            device_uuid=device.uuid,
            timestamp=recorded_at,
            trigger=trigger,
            distance_cm=self._to_decimal(distance_cm),
            baseline_cm=self._to_decimal(baseline_cm),
            image_path=relative_path,
            image_filename=original_filename or filename,
            image_mime_type=mime,
            image_size_bytes=len(image_bytes),
            stored_on_sd=stored_on_sd,
            payload=extra or {},
        )
        session.add(photo)

        device.last_seen = recorded_at
        device.last_status_payload = {
            "message": "motion_photo",
            "status": "ok",
            "data": {
                "trigger": trigger,
                "distance_cm": distance_cm,
                "baseline_cm": baseline_cm,
                "stored_on_sd": stored_on_sd,
                "image_size_bytes": len(image_bytes),
            },
        }

        await session.commit()
        await session.refresh(photo)

        if trigger != "manual":
            await self._broadcast_alert(
                session,
                device,
                kind="motion",
                severity=trigger,
                description=self._motion_description(trigger, distance_cm),
                recorded_at=recorded_at,
                extra={"distance_cm": distance_cm, "photo_id": photo.id},
            )

        return PhotoAccepted(
            device_uuid=device.uuid,
            photo_id=photo.id,
            recorded_at=recorded_at,
            stored_on_sd=stored_on_sd,
        )

    @staticmethod
    def _motion_description(trigger: str, distance_cm: float | None) -> str:
        base = "Тревога: движение" if trigger == "alarm" else "Обнаружено движение"
        if distance_cm is not None:
            base += f" на {distance_cm:g} см"
        return base

    async def record_motion_distance(
        self,
        session: AsyncSession,
        device: Device,
        payload: MotionDistanceRequest,
    ) -> TelemetryAccepted:
        return await self._record_status(
            session,
            device,
            message=payload.message,
            status=payload.status,
            data=payload.data.model_dump(exclude_none=True),
            battery_voltage=None,
        )

    # ── WaterLeakSensor ───────────────────────────────────────────────────────
    async def record_leak_event(
        self,
        session: AsyncSession,
        device: Device,
        payload: LeakEventRequest,
    ) -> TelemetryAccepted:
        recorded_at = utcnow()
        data = payload.data.model_dump(exclude_none=True)

        session.add(
            LeakEvent(
                device_uuid=device.uuid,
                timestamp=recorded_at,
                event_type=payload.data.event_type,
                temperature=self._to_decimal(payload.data.temperature),
                humidity=self._to_decimal(payload.data.humidity),
                pressure=self._to_decimal(payload.data.pressure),
                adc_value=payload.data.adc_value,
                payload={"message": payload.message, "status": payload.status, "data": data},
            )
        )

        device.last_seen = recorded_at
        device.last_status_payload = {
            "message": payload.message,
            "status": payload.status,
            "data": data,
        }

        await session.commit()
        await control_service.dispatch_alarm(session, device, payload.data.event_type)
        await self._broadcast_alert(
            session,
            device,
            kind="leak",
            severity=payload.data.event_type,
            description=self._leak_description(payload.data.event_type),
            recorded_at=recorded_at,
        )
        return TelemetryAccepted(device_uuid=device.uuid, recorded_at=recorded_at)

    @staticmethod
    def _leak_description(event_type: str) -> str:
        return {
            "leak": "Протечка воды",
            "temp_high": "Перегрев",
            "temp_low": "Переохлаждение",
            "pressure_high": "Давление выше нормы",
            "pressure_low": "Давление ниже нормы",
        }.get(event_type, f"Тревога: {event_type}")

    async def record_leak_status(
        self,
        session: AsyncSession,
        device: Device,
        payload: LeakStatusRequest,
    ) -> TelemetryAccepted:
        return await self._record_status(
            session,
            device,
            message=payload.message,
            status=payload.status,
            data=payload.data.model_dump(exclude_none=True),
            battery_voltage=None,
        )

    def _build_photo_path(self, device_uuid, mime: str) -> tuple[str, str, str]:
        extension = _MIME_EXTENSIONS.get(mime, ".jpg")
        stamp = utcnow().strftime("%Y%m%dT%H%M%S")
        filename = f"{stamp}_{uuid4().hex[:8]}{extension}"
        safe_uuid = re.sub(r"[^0-9a-fA-F-]", "", str(device_uuid))
        relative_path = os.path.join(safe_uuid, filename).replace("\\", "/")
        absolute_path = os.path.join(settings.photo_storage_dir, safe_uuid, filename)
        return relative_path, absolute_path, filename

    def absolute_photo_path(self, relative_path: str) -> str:
        return os.path.join(settings.photo_storage_dir, relative_path.replace("/", os.sep))

    def _to_decimal(self, value: float | int | None, *, fallback: str | None = None) -> Decimal | None:
        if value is None:
            if fallback is None:
                return None
            return Decimal(fallback)
        return Decimal(str(value))

    async def _record_status(
        self,
        session: AsyncSession,
        device: Device,
        *,
        message: str,
        status: str,
        data: dict,
        battery_voltage: float | None,
    ) -> TelemetryAccepted:
        recorded_at = utcnow()

        device.last_seen = recorded_at
        if battery_voltage is not None:
            device.battery_level = self._to_decimal(battery_voltage)
        device.last_status_payload = {
            "message": message,
            "status": status,
            "data": data,
        }

        await session.commit()
        return TelemetryAccepted(device_uuid=device.uuid, recorded_at=recorded_at)


telemetry_service = TelemetryService()
