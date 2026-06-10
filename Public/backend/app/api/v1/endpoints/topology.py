from __future__ import annotations

import os
from uuid import UUID

from fastapi import APIRouter, Depends, File, UploadFile
from fastapi.responses import FileResponse
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import get_current_user, get_db_session
from app.config import settings
from app.core.exceptions import ApiException
from app.schemas.common import ApiResponse
from app.schemas.topology import (
    ObjectCreateRequest,
    ObjectDetail,
    ObjectListItem,
    ObjectUpdateRequest,
    PlaceableDevice,
    PlacementRead,
    PlacementUpsertRequest,
    RoomCreateRequest,
    RoomRead,
    RoomUpdateRequest,
)
from app.services.topology import topology_service
from app.utils.responses import api_response

router = APIRouter()


@router.get("", response_model=ApiResponse[list[ObjectListItem]], summary="List objects visible to the user")
async def list_objects(
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.list_objects(session, current_user)
    return api_response("ok", "Objects loaded", [item.model_dump() for item in result])


@router.post("", response_model=ApiResponse[ObjectListItem], summary="Create a new object")
async def create_object(
    payload: ObjectCreateRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.create_object(session, current_user, payload)
    return api_response("ok", "Object created", result.model_dump())


@router.get(
    "/placeable-devices",
    response_model=ApiResponse[list[PlaceableDevice]],
    summary="List devices the user can pin onto plans, with current placement",
)
async def list_placeable_devices(
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.list_placeable_devices(session, current_user)
    return api_response("ok", "Placeable devices loaded", [item.model_dump() for item in result])


@router.get("/{object_uuid}", response_model=ApiResponse[ObjectDetail], summary="Object detail with rooms and pins")
async def get_object(
    object_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.get_object_detail(session, current_user, object_uuid)
    return api_response("ok", "Object loaded", result.model_dump())


@router.patch("/{object_uuid}", response_model=ApiResponse[ObjectListItem], summary="Rename / edit an object")
async def update_object(
    object_uuid: UUID,
    payload: ObjectUpdateRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.update_object(session, current_user, object_uuid, payload)
    return api_response("ok", "Object updated", result.model_dump())


@router.delete("/{object_uuid}", response_model=ApiResponse[dict[str, str]], summary="Delete an object")
async def delete_object(
    object_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    await topology_service.delete_object(session, current_user, object_uuid)
    return api_response("ok", "Object deleted", {"uuid": str(object_uuid)})


# ── Rooms ──────────────────────────────────────────────────────────────────────
@router.post("/{object_uuid}/rooms", response_model=ApiResponse[RoomRead], summary="Create a room in an object")
async def create_room(
    object_uuid: UUID,
    payload: RoomCreateRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.create_room(session, current_user, object_uuid, payload)
    return api_response("ok", "Room created", result.model_dump())


@router.patch(
    "/{object_uuid}/rooms/{room_uuid}",
    response_model=ApiResponse[RoomRead],
    summary="Rename a room",
)
async def update_room(
    object_uuid: UUID,
    room_uuid: UUID,
    payload: RoomUpdateRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.update_room(session, current_user, object_uuid, room_uuid, payload)
    return api_response("ok", "Room updated", result.model_dump())


@router.delete(
    "/{object_uuid}/rooms/{room_uuid}",
    response_model=ApiResponse[dict[str, str]],
    summary="Delete a room",
)
async def delete_room(
    object_uuid: UUID,
    room_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    await topology_service.delete_room(session, current_user, object_uuid, room_uuid)
    return api_response("ok", "Room deleted", {"uuid": str(room_uuid)})


@router.post(
    "/{object_uuid}/rooms/{room_uuid}/plan",
    response_model=ApiResponse[RoomRead],
    summary="Upload a floor-plan image for a room",
)
async def upload_room_plan(
    object_uuid: UUID,
    room_uuid: UUID,
    image: UploadFile = File(..., description="Floor-plan image (png/jpeg/webp/svg)"),
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    image_bytes = await image.read()
    if not image_bytes:
        raise ApiException(status_code=400, message="Uploaded plan image is empty")
    if len(image_bytes) > settings.max_photo_bytes:
        raise ApiException(status_code=413, message="Plan image exceeds the maximum allowed size")
    result = await topology_service.save_room_plan(
        session,
        current_user,
        object_uuid,
        room_uuid,
        image_bytes=image_bytes,
        content_type=image.content_type,
    )
    return api_response("ok", "Room plan stored", result.model_dump())


@router.get(
    "/{object_uuid}/rooms/{room_uuid}/plan/file",
    summary="Download a room's floor-plan image",
)
async def download_room_plan(
    object_uuid: UUID,
    room_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> FileResponse:
    absolute_path, mime = await topology_service.get_room_plan(session, current_user, object_uuid, room_uuid)
    return FileResponse(absolute_path, media_type=mime, filename=os.path.basename(absolute_path))


# ── Placements ─────────────────────────────────────────────────────────────────
@router.put(
    "/{object_uuid}/rooms/{room_uuid}/placements",
    response_model=ApiResponse[PlacementRead],
    summary="Pin (or move) a device onto a room plan",
)
async def upsert_placement(
    object_uuid: UUID,
    room_uuid: UUID,
    payload: PlacementUpsertRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    result = await topology_service.upsert_placement(session, current_user, object_uuid, room_uuid, payload)
    return api_response("ok", "Device placed", result.model_dump())


@router.delete(
    "/{object_uuid}/rooms/{room_uuid}/placements/{device_uuid}",
    response_model=ApiResponse[dict[str, str]],
    summary="Remove a device pin from a room plan",
)
async def delete_placement(
    object_uuid: UUID,
    room_uuid: UUID,
    device_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    await topology_service.delete_placement(session, current_user, object_uuid, room_uuid, device_uuid)
    return api_response("ok", "Device unpinned", {"device_uuid": str(device_uuid)})
