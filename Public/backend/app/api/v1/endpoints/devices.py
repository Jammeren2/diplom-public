from __future__ import annotations

from uuid import UUID

from fastapi import APIRouter, Depends, Query
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import AuthContext, get_auth_context, get_current_user, get_db_session
from app.core.exceptions import ApiException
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
    DeviceTokenResponse,
)
from app.schemas.telemetry import ImpactEventRead, SensorDataRead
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
async def authenticate_device(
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
async def claim_device(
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
