from __future__ import annotations

import os
from uuid import UUID

from fastapi import APIRouter, Depends, Query
from fastapi.responses import FileResponse
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import get_current_device, get_current_user, get_db_session
from app.core.exceptions import ApiException
from app.schemas.common import ApiResponse
from app.schemas.control import (
    DeviceLinkCreate,
    DeviceLinkDetail,
    DeviceLinkRead,
    DeviceLinkUpdate,
    IRCommandCreate,
    IRCommandRead,
)
from app.schemas.telemetry import LeakEventRead, MotionPhotoRead
from app.services.control import control_service
from app.services.telemetry import telemetry_service
from app.utils.responses import api_response

router = APIRouter()


# ── IR controller command queue ───────────────────────────────────────────────
@router.post(
    "/{device_uuid}/ir/commands",
    response_model=ApiResponse[IRCommandRead],
    summary="Queue an IR command (power on/off, set temperature) for an IR controller",
)
async def create_ir_command(
    device_uuid: UUID,
    payload: IRCommandCreate,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.enqueue_ir_command(session, current_user, device_uuid, payload)
    return api_response("ok", "IR command queued", result.model_dump())


@router.get(
    "/{device_uuid}/ir/commands",
    response_model=ApiResponse[list[IRCommandRead]],
    summary="List recent IR commands for an IR controller",
)
async def list_ir_commands(
    device_uuid: UUID,
    limit: int = Query(50, ge=1, le=200),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.list_ir_commands(session, current_user, device_uuid, limit)
    return api_response("ok", "IR commands loaded", [item.model_dump() for item in result])


@router.post(
    "/{device_uuid}/ir/commands/claim",
    response_model=ApiResponse[list[IRCommandRead]],
    summary="Device-facing: fetch pending IR commands and mark them delivered",
)
async def claim_ir_commands(
    device_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_device=Depends(get_current_device),
) -> dict:
    if current_device.uuid != device_uuid:
        raise ApiException(status_code=403, message="Device can only poll its own command queue")
    result = await control_service.claim_pending_ir_commands(session, current_device)
    return api_response("ok", "Pending IR commands delivered", [item.model_dump() for item in result])


# ── Motion photos ──────────────────────────────────────────────────────────────
@router.get(
    "/{device_uuid}/photos",
    response_model=ApiResponse[list[MotionPhotoRead]],
    summary="List motion-camera photos for a device",
)
async def list_motion_photos(
    device_uuid: UUID,
    limit: int = Query(50, ge=1, le=200),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.list_motion_photos(session, current_user, device_uuid, limit)
    return api_response("ok", "Motion photos loaded", [item.model_dump() for item in result])


@router.get(
    "/{device_uuid}/photos/{photo_id}/file",
    summary="Download the binary image for a motion-camera photo",
)
async def download_motion_photo(
    device_uuid: UUID,
    photo_id: int,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> FileResponse:
    photo = await control_service.get_owned_motion_photo(session, current_user, device_uuid, photo_id)
    absolute_path = telemetry_service.absolute_photo_path(photo.image_path)
    if not os.path.isfile(absolute_path):
        raise ApiException(status_code=404, message="Photo file is missing on the server")
    return FileResponse(
        absolute_path,
        media_type=photo.image_mime_type or "image/jpeg",
        filename=photo.image_filename or os.path.basename(absolute_path),
    )


# ── Water-leak / temperature alarm history ─────────────────────────────────────
@router.get(
    "/{device_uuid}/leaks",
    response_model=ApiResponse[list[LeakEventRead]],
    summary="List water-leak / temperature alarm events for a device",
)
async def list_leak_events(
    device_uuid: UUID,
    limit: int = Query(50, ge=1, le=200),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.list_leak_events(session, current_user, device_uuid, limit)
    return api_response("ok", "Leak events loaded", [item.model_dump() for item in result])


# ── Device interaction links (alarm → camera capture) ──────────────────────────
@router.post(
    "/{device_uuid}/links",
    response_model=ApiResponse[DeviceLinkRead],
    summary="Create an interaction link so a sensor alarm triggers a camera capture",
)
async def create_device_link(
    device_uuid: UUID,
    payload: DeviceLinkCreate,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.create_link(session, current_user, device_uuid, payload)
    return api_response("ok", "Interaction link created", result.model_dump())


@router.get(
    "/{device_uuid}/links",
    response_model=ApiResponse[list[DeviceLinkDetail]],
    summary="List interaction links targeting a camera",
)
async def list_device_links(
    device_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.list_links_for_target(session, current_user, device_uuid)
    return api_response("ok", "Interaction links loaded", [item.model_dump() for item in result])


@router.put(
    "/{device_uuid}/links/{link_id}",
    response_model=ApiResponse[DeviceLinkRead],
    summary="Update an interaction link",
)
async def update_device_link(
    device_uuid: UUID,
    link_id: int,
    payload: DeviceLinkUpdate,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await control_service.update_link(session, current_user, device_uuid, link_id, payload)
    return api_response("ok", "Interaction link updated", result.model_dump())


@router.delete(
    "/{device_uuid}/links/{link_id}",
    response_model=ApiResponse[dict],
    summary="Delete an interaction link",
)
async def delete_device_link(
    device_uuid: UUID,
    link_id: int,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    await control_service.delete_link(session, current_user, device_uuid, link_id)
    return api_response("ok", "Interaction link deleted", {})
