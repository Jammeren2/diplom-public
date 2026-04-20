from __future__ import annotations

from decimal import Decimal

from sqlalchemy.ext.asyncio import AsyncSession

from app.database import utcnow
from app.models.device import Device
from app.models.history import ImpactEvent, SensorData
from app.schemas.telemetry import (
    AirSensorDataRequest,
    AirStatusRequest,
    ImpactEventRequest,
    ImpactStatusRequest,
    TelemetryAccepted,
)


class TelemetryService:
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
        return TelemetryAccepted(device_uuid=device.uuid, recorded_at=recorded_at)

    async def record_air_data(
        self,
        session: AsyncSession,
        device: Device,
        payload: AirSensorDataRequest,
    ) -> TelemetryAccepted:
        recorded_at = utcnow()
        data = payload.data.model_dump(exclude_none=True)
        gas_level = self._extract_gas_level(payload)

        session.add(
            SensorData(
                device_uuid=device.uuid,
                timestamp=recorded_at,
                temperature=self._to_decimal(payload.data.temp_c),
                humidity=self._to_decimal(payload.data.humidity_pct),
                pressure=self._to_decimal(payload.data.pressure_hpa),
                gas_level=self._to_decimal(gas_level),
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
        return TelemetryAccepted(device_uuid=device.uuid, recorded_at=recorded_at)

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

    def _extract_gas_level(self, payload: AirSensorDataRequest) -> int | None:
        candidates: list[int] = []
        for item in payload.data.mq:
            if item.percent is not None:
                candidates.append(item.percent)
            elif item.mv is not None:
                candidates.append(item.mv)
            elif item.raw is not None:
                candidates.append(item.raw)
        if not candidates:
            return None
        return max(candidates)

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
