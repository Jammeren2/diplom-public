from __future__ import annotations

from uuid import UUID

from fastapi import APIRouter, Depends, File, Form, UploadFile
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import get_current_device, get_db_session
from app.config import settings
from app.core.exceptions import ApiException
from app.schemas.common import ApiResponse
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
from app.services.devices import (
    AIR_DEVICE_TYPE,
    IMPACT_DEVICE_TYPE,
    LEAK_DEVICE_TYPE,
    MOTION_DEVICE_TYPE,
)
from app.services.telemetry import telemetry_service
from app.utils.responses import api_response

router = APIRouter()


def _ensure_device_uuid_matches(path_uuid: UUID, payload_uuid: UUID | str | None, current_uuid: UUID) -> None:
    if path_uuid != current_uuid:
        raise ApiException(status_code=403, message="Device can only publish to its own endpoint")
    if payload_uuid is not None and str(payload_uuid) != str(path_uuid):
        raise ApiException(status_code=409, message="Payload UUID does not match request path")


def _ensure_device_type(actual_type: str, expected_type: str) -> None:
    if actual_type != expected_type:
        raise ApiException(
            status_code=403,
            message=f"Endpoint is available only for {expected_type} devices",
        )


@router.post(
    "/{device_uuid}/impact/status",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store impact detector status heartbeat",
)
async def publish_impact_status(
    device_uuid: UUID,
    payload: ImpactStatusRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, IMPACT_DEVICE_TYPE)
    result = await telemetry_service.record_impact_status(session, current_device, payload)
    return api_response("ok", "Impact detector status stored", result.model_dump())


@router.post(
    "/{device_uuid}/impact/event",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store impact event",
)
async def publish_impact_event(
    device_uuid: UUID,
    payload: ImpactEventRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, IMPACT_DEVICE_TYPE)
    result = await telemetry_service.record_impact_event(session, current_device, payload)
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
    _ensure_device_type(current_device.device_type.name, AIR_DEVICE_TYPE)
    result = await telemetry_service.record_air_data(session, current_device, payload)
    return api_response("ok", "Air data stored", result.model_dump())


@router.post(
    "/{device_uuid}/air/status",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store air station status heartbeat",
)
async def publish_air_status(
    device_uuid: UUID,
    payload: AirStatusRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, AIR_DEVICE_TYPE)
    result = await telemetry_service.record_air_status(session, current_device, payload)
    return api_response("ok", "Air station status stored", result.model_dump())


@router.post(
    "/{device_uuid}/motion/photo",
    response_model=ApiResponse[PhotoAccepted],
    summary="Upload a motion-triggered photo with distance metadata",
)
async def publish_motion_photo(
    device_uuid: UUID,
    image: UploadFile = File(..., description="Captured JPEG/PNG frame"),
    distance_cm: float | None = Form(None),
    baseline_cm: float | None = Form(None),
    trigger: str = Form("motion"),
    stored_on_sd: bool = Form(False),
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, None, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, MOTION_DEVICE_TYPE)
    if trigger not in {"motion", "alarm", "manual"}:
        raise ApiException(status_code=400, message="trigger must be one of motion/alarm/manual")

    image_bytes = await image.read()
    if not image_bytes:
        raise ApiException(status_code=400, message="Uploaded image is empty")
    if len(image_bytes) > settings.max_photo_bytes:
        raise ApiException(status_code=413, message="Uploaded image exceeds the maximum allowed size")

    result = await telemetry_service.record_motion_photo(
        session,
        current_device,
        image_bytes=image_bytes,
        content_type=image.content_type,
        original_filename=image.filename,
        distance_cm=distance_cm,
        baseline_cm=baseline_cm,
        trigger=trigger,
        stored_on_sd=stored_on_sd,
    )
    return api_response("ok", "Motion photo stored", result.model_dump())


@router.post(
    "/{device_uuid}/motion/distance",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store a motion-camera distance heartbeat",
)
async def publish_motion_distance(
    device_uuid: UUID,
    payload: MotionDistanceRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, MOTION_DEVICE_TYPE)
    result = await telemetry_service.record_motion_distance(session, current_device, payload)
    return api_response("ok", "Motion distance stored", result.model_dump())


@router.post(
    "/{device_uuid}/leak/event",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store a water-leak / temperature alarm event",
)
async def publish_leak_event(
    device_uuid: UUID,
    payload: LeakEventRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, LEAK_DEVICE_TYPE)
    result = await telemetry_service.record_leak_event(session, current_device, payload)
    return api_response("ok", "Leak event stored", result.model_dump())


@router.post(
    "/{device_uuid}/leak/status",
    response_model=ApiResponse[TelemetryAccepted],
    summary="Store a water-leak sensor status heartbeat",
)
async def publish_leak_status(
    device_uuid: UUID,
    payload: LeakStatusRequest,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    _ensure_device_uuid_matches(device_uuid, payload.uuid, current_device.uuid)
    _ensure_device_type(current_device.device_type.name, LEAK_DEVICE_TYPE)
    result = await telemetry_service.record_leak_status(session, current_device, payload)
    return api_response("ok", "Leak status stored", result.model_dump())
