from __future__ import annotations

from datetime import datetime
from decimal import Decimal
from typing import Literal
from uuid import UUID

from fastapi import APIRouter, Depends, Query, Request
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import AuthContext, get_auth_context, get_current_user, get_db_session
from app.config import settings
from app.core.exceptions import ApiException
from app.core.ratelimit import limiter
from app.schemas.common import ApiResponse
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
from app.services.devices import device_service
from app.utils.responses import api_response

router = APIRouter()


@router.post(
    "/register",
    response_model=ApiResponse[DeviceRegistrationSuccess | DeviceRegistrationPending],
    summary="Register device and wait for claim",
)
async def register_device(
    payload: DeviceRegisterRequest,
    session: AsyncSession = Depends(get_db_session),
) -> dict:
    result = await device_service.register_device(session, payload)
    if isinstance(result, DeviceRegistrationSuccess):
        return api_response("ok", "Device registration completed", result.model_dump())
    return api_response("info", "Device is waiting for dashboard claim", result.model_dump())


@router.post(
    "/auth",
    response_model=ApiResponse[DeviceTokenResponse],
    summary="Authenticate device and issue tokens",
)
@limiter.limit(settings.auth_rate_limit)
async def authenticate_device(
    request: Request,
    payload: DeviceAuthRequest,
    session: AsyncSession = Depends(get_db_session),
) -> dict:
    result = await device_service.authenticate_device(session, payload)
    return api_response("ok", "Device authenticated", result.model_dump())


@router.post(
    "/claim",
    response_model=ApiResponse[DeviceClaimResponse],
    summary="Claim device from dashboard",
)
@limiter.limit(settings.auth_rate_limit)
async def claim_device(
    request: Request,
    payload: DeviceClaimRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.claim_device(session, current_user, payload)
    return api_response("ok", "Device claimed successfully", result.model_dump())


@router.get(
    "",
    response_model=ApiResponse[list[DeviceListItem]],
    summary="List devices available to current user",
)
async def list_devices(
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.list_user_devices(session, current_user)
    return api_response("ok", "Devices loaded", [item.model_dump() for item in result])


@router.get(
    "/{device_uuid}",
    response_model=ApiResponse[DeviceDetail],
    summary="Get detailed device view for dashboard",
)
async def get_device_detail(
    device_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.get_device_detail(session, current_user, device_uuid)
    return api_response("ok", "Device details loaded", result.model_dump())


@router.post(
    "/{device_uuid}/share",
    response_model=ApiResponse[DeviceShareResponse],
    summary="Share own device with another dashboard user",
)
async def share_device(
    device_uuid: UUID,
    payload: DeviceShareRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.share_device(session, current_user, device_uuid, payload)
    return api_response("ok", "Device shared successfully", result.model_dump())


@router.delete(
    "/{device_uuid}",
    response_model=ApiResponse[dict[str, str]],
    summary="Delete own device",
)
async def delete_device(
    device_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    await device_service.delete_owned_device(session, current_user, device_uuid)
    return api_response("ok", "Device deleted", {"uuid": str(device_uuid)})


@router.get(
    "/{device_uuid}/config",
    response_model=ApiResponse[DeviceConfigResponse],
    summary="Get device configuration",
)
async def get_device_config(
    device_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    auth_context: AuthContext = Depends(get_auth_context),
) -> dict:
    if auth_context.kind == "device":
        if auth_context.device is None or auth_context.device.uuid != device_uuid:
            raise ApiException(status_code=403, message="Device can only read its own config")
        result = device_service.serialize_config(auth_context.device)
    else:
        result = await device_service.get_device_config_for_user(session, auth_context.user, device_uuid)
    return api_response("ok", "Device configuration loaded", result.model_dump())


@router.put(
    "/{device_uuid}/config",
    response_model=ApiResponse[DeviceConfigResponse],
    summary="Update device configuration from dashboard",
)
async def update_device_config(
    device_uuid: UUID,
    payload: DeviceConfigUpdateRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.update_device_config(session, current_user, device_uuid, payload)
    return api_response("ok", "Device configuration updated", result.model_dump())


@router.get(
    "/{device_uuid}/impacts",
    response_model=ApiResponse[list[ImpactEventRead]],
    summary="List device impact history",
)
async def list_device_impacts(
    device_uuid: UUID,
    limit: int = Query(50, ge=1, le=200, description="Maximum number of records to return"),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.list_impact_history(session, current_user, device_uuid, limit)
    return api_response("ok", "Impact history loaded", [item.model_dump() for item in result])


@router.get(
    "/{device_uuid}/history/impacts",
    response_model=ApiResponse[ImpactHistoryResponse],
    summary="List device impact history with dashboard filters",
)
async def list_filtered_device_impacts(
    device_uuid: UUID,
    start_at: datetime | None = Query(None, description="Inclusive start timestamp"),
    end_at: datetime | None = Query(None, description="Inclusive end timestamp"),
    limit: int = Query(1000, ge=1, le=1000, description="Maximum number of records to return"),
    offset: int = Query(0, ge=0, description="Records to skip after filtering"),
    order: Literal["asc", "desc"] = Query("desc", description="Timestamp ordering"),
    severity: Literal["light", "strong"] | None = Query(None, description="Impact severity"),
    min_acceleration: Decimal | None = Query(None, ge=0, description="Minimum acceleration in g"),
    max_acceleration: Decimal | None = Query(None, ge=0, description="Maximum acceleration in g"),
    min_vbat: Decimal | None = Query(None, ge=0, description="Minimum battery voltage"),
    max_vbat: Decimal | None = Query(None, ge=0, description="Maximum battery voltage"),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    _ensure_date_range(start_at, end_at)
    _ensure_min_max("acceleration", min_acceleration, max_acceleration)
    _ensure_min_max("vbat", min_vbat, max_vbat)
    result = await device_service.list_filtered_impact_history(
        session,
        current_user,
        device_uuid,
        start_at=start_at,
        end_at=end_at,
        limit=limit,
        offset=offset,
        order=order,
        severity=severity,
        min_acceleration=min_acceleration,
        max_acceleration=max_acceleration,
        min_vbat=min_vbat,
        max_vbat=max_vbat,
    )
    return api_response("ok", "Filtered impact history loaded", result.model_dump())


@router.get(
    "/{device_uuid}/sensor-data",
    response_model=ApiResponse[list[SensorDataRead]],
    summary="List device sensor history",
)
async def list_device_sensor_data(
    device_uuid: UUID,
    limit: int = Query(50, ge=1, le=200, description="Maximum number of records to return"),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await device_service.list_sensor_history(session, current_user, device_uuid, limit)
    return api_response("ok", "Sensor history loaded", [item.model_dump() for item in result])


@router.get(
    "/{device_uuid}/history/sensor-data",
    response_model=ApiResponse[SensorHistoryResponse],
    summary="List device sensor history with dashboard filters",
)
async def list_filtered_device_sensor_data(
    device_uuid: UUID,
    start_at: datetime | None = Query(None, description="Inclusive start timestamp"),
    end_at: datetime | None = Query(None, description="Inclusive end timestamp"),
    limit: int = Query(1000, ge=1, le=1000, description="Maximum number of records to return"),
    offset: int = Query(0, ge=0, description="Records to skip after filtering"),
    order: Literal["asc", "desc"] = Query("desc", description="Timestamp ordering"),
    min_temperature: Decimal | None = Query(None, description="Minimum temperature"),
    max_temperature: Decimal | None = Query(None, description="Maximum temperature"),
    min_humidity: Decimal | None = Query(None, ge=0, description="Minimum humidity percent"),
    max_humidity: Decimal | None = Query(None, ge=0, description="Maximum humidity percent"),
    min_pressure: Decimal | None = Query(None, ge=0, description="Minimum pressure"),
    max_pressure: Decimal | None = Query(None, ge=0, description="Maximum pressure"),
    min_co2_ppm: int | None = Query(None, ge=0, description="Minimum CO2 ppm"),
    max_co2_ppm: int | None = Query(None, ge=0, description="Maximum CO2 ppm"),
    min_vbat: Decimal | None = Query(None, ge=0, description="Minimum battery voltage"),
    max_vbat: Decimal | None = Query(None, ge=0, description="Maximum battery voltage"),
    min_rssi: int | None = Query(None, description="Minimum RSSI"),
    max_rssi: int | None = Query(None, description="Maximum RSSI"),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    _ensure_date_range(start_at, end_at)
    _ensure_min_max("temperature", min_temperature, max_temperature)
    _ensure_min_max("humidity", min_humidity, max_humidity)
    _ensure_min_max("pressure", min_pressure, max_pressure)
    _ensure_min_max("co2_ppm", min_co2_ppm, max_co2_ppm)
    _ensure_min_max("vbat", min_vbat, max_vbat)
    _ensure_min_max("rssi", min_rssi, max_rssi)
    result = await device_service.list_filtered_sensor_history(
        session,
        current_user,
        device_uuid,
        start_at=start_at,
        end_at=end_at,
        limit=limit,
        offset=offset,
        order=order,
        min_temperature=min_temperature,
        max_temperature=max_temperature,
        min_humidity=min_humidity,
        max_humidity=max_humidity,
        min_pressure=min_pressure,
        max_pressure=max_pressure,
        min_co2_ppm=min_co2_ppm,
        max_co2_ppm=max_co2_ppm,
        min_vbat=min_vbat,
        max_vbat=max_vbat,
        min_rssi=min_rssi,
        max_rssi=max_rssi,
    )
    return api_response("ok", "Filtered sensor history loaded", result.model_dump())


@router.get(
    "/{device_uuid}/history/leaks",
    response_model=ApiResponse[LeakHistoryResponse],
    summary="List leak/temperature alarm history with dashboard filters",
)
async def list_filtered_leak_events(
    device_uuid: UUID,
    start_at: datetime | None = Query(None, description="Inclusive start timestamp"),
    end_at: datetime | None = Query(None, description="Inclusive end timestamp"),
    limit: int = Query(1000, ge=1, le=1000, description="Maximum number of records to return"),
    offset: int = Query(0, ge=0, description="Records to skip after filtering"),
    order: Literal["asc", "desc"] = Query("desc", description="Timestamp ordering"),
    event_type: Literal["temp_high", "temp_low", "leak", "pressure_high", "pressure_low"] | None = Query(
        None, description="Filter by alarm event type"
    ),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    _ensure_date_range(start_at, end_at)
    result = await device_service.list_filtered_leak_history(
        session,
        current_user,
        device_uuid,
        start_at=start_at,
        end_at=end_at,
        limit=limit,
        offset=offset,
        order=order,
        event_type=event_type,
    )
    return api_response("ok", "Filtered leak history loaded", result.model_dump())


@router.get(
    "/{device_uuid}/history/photos",
    response_model=ApiResponse[PhotoHistoryResponse],
    summary="List motion-camera photo history with dashboard filters",
)
async def list_filtered_motion_photos(
    device_uuid: UUID,
    start_at: datetime | None = Query(None, description="Inclusive start timestamp"),
    end_at: datetime | None = Query(None, description="Inclusive end timestamp"),
    limit: int = Query(1000, ge=1, le=1000, description="Maximum number of records to return"),
    offset: int = Query(0, ge=0, description="Records to skip after filtering"),
    order: Literal["asc", "desc"] = Query("desc", description="Timestamp ordering"),
    trigger: Literal["motion", "alarm", "manual"] | None = Query(None, description="Filter by capture trigger"),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    _ensure_date_range(start_at, end_at)
    result = await device_service.list_filtered_photo_history(
        session,
        current_user,
        device_uuid,
        start_at=start_at,
        end_at=end_at,
        limit=limit,
        offset=offset,
        order=order,
        trigger=trigger,
    )
    return api_response("ok", "Filtered photo history loaded", result.model_dump())


def _ensure_date_range(start_at: datetime | None, end_at: datetime | None) -> None:
    if start_at is not None and end_at is not None and start_at > end_at:
        raise ApiException(status_code=400, message="start_at must be earlier than end_at")


def _ensure_min_max(name: str, minimum: Decimal | int | None, maximum: Decimal | int | None) -> None:
    if minimum is not None and maximum is not None and minimum > maximum:
        raise ApiException(status_code=400, message=f"min_{name} must not be greater than max_{name}")
