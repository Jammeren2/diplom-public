from __future__ import annotations

from uuid import UUID

from fastapi import APIRouter, Depends
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import get_current_device, get_db_session
from app.core.exceptions import ApiException
from app.schemas.common import ApiResponse
from app.schemas.telemetry import (
    AirSensorDataRequest,
    DeviceHeartbeatRequest,
    ImpactEventRequest,
    TelemetryAccepted,
)
from app.services.telemetry import telemetry_service
from app.utils.responses import api_response

router = APIRouter()


def _ensure_device_uuid_matches(path_uuid: UUID, payload_uuid: UUID | str | None, current_uuid: UUID) -> None:
    if path_uuid != current_uuid:
        raise ApiException(status_code=403, message="Device can only publish to its own endpoint")
    if payload_uuid is not None and str(payload_uuid) != str(path_uuid):
        raise ApiException(status_code=409, message="Payload UUID does not match request path")


@router.post(
    "/{device_uuid}/heartbeat",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store device heartbeat",
)
async def publish_heartbeat(
    device_uuid: UUID,
    payload: DeviceHeartbeatRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    result = await telemetry_service.record_heartbeat(session, current_device, payload)
    return api_response("ok", "Heartbeat stored", result.model_dump())


@router.post(
    "/{device_uuid}/impacts",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store impact event",
)
async def publish_impact(
    device_uuid: UUID,
    payload: ImpactEventRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    result = await telemetry_service.record_impact(session, current_device, payload)
    return api_response("ok", "Impact event stored", result.model_dump())


@router.post(
    "/{device_uuid}/air/data",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store air quality measurements",
)
async def publish_air_data(
    device_uuid: UUID,
    payload: AirSensorDataRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    result = await telemetry_service.record_air_data(session, current_device, payload)
    return api_response("ok", "Air data stored", result.model_dump())


@router.post(
    "/{device_uuid}/air/status",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store air station status heartbeat",
)
async def publish_air_status(
    device_uuid: UUID,
    payload: DeviceHeartbeatRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    result = await telemetry_service.record_heartbeat(session, current_device, payload)
    return api_response("ok", "Air station status stored", result.model_dump())
