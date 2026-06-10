from __future__ import annotations

import logging
from uuid import UUID

from fastapi import APIRouter, Query, WebSocket, WebSocketDisconnect
from sqlalchemy import select
from sqlalchemy.orm import selectinload

from app.core.exceptions import ApiException
from app.core.security import decode_access_token
from app.database import AsyncSessionFactory, utcnow
from app.models.device import Device
from app.models.user import User
from app.services.ws_manager import device_ws_manager, user_ws_manager

logger = logging.getLogger(__name__)

router = APIRouter()


async def _authenticate_ws_device(device_uuid: UUID, token: str) -> Device | None:
    """Validate a device access token for a websocket handshake.

    Returns the loaded Device on success, or None if the token is invalid,
    the scope is wrong, the subject does not match the path, or the device is
    not authorized.
    """
    try:
        claims = decode_access_token(token)
    except ApiException:
        return None

    if claims.get("scope") != "device" or claims.get("sub") != str(device_uuid):
        return None

    async with AsyncSessionFactory() as session:
        stmt = (
            select(Device)
            .options(selectinload(Device.device_type))
            .where(Device.uuid == device_uuid)
        )
        device = (await session.execute(stmt)).scalar_one_or_none()
        if device is None or not device.is_authorized:
            return None
        return device


async def _authenticate_ws_user(token: str) -> User | None:
    """Validate a user access token for a browser websocket handshake.

    Returns the loaded User on success, or None if the token is invalid, the scope
    is wrong, the session claim is missing, or the user is not active.
    """
    try:
        claims = decode_access_token(token)
    except ApiException:
        return None

    if claims.get("scope") != "user" or not claims.get("session_uuid"):
        return None

    subject = claims.get("sub")
    if not subject:
        return None

    try:
        user_uuid = UUID(str(subject))
    except ValueError:
        return None

    async with AsyncSessionFactory() as session:
        user = await session.get(User, user_uuid)
        if user is None or not user.is_active:
            return None
        return user


@router.websocket("/ws/user")
async def user_websocket(
    websocket: WebSocket,
    token: str = Query(..., description="User access token (same JWT used for HTTP)"),
) -> None:
    user = await _authenticate_ws_user(token)
    if user is None:
        await websocket.close(code=4401)
        return

    await user_ws_manager.connect(user.uuid, websocket)
    await websocket.send_json({"type": "connected", "user_uuid": str(user.uuid), "at": utcnow().isoformat()})
    try:
        while True:
            # The server only pushes events; inbound frames are pings/acks we drain.
            await websocket.receive_text()
    except WebSocketDisconnect:
        pass
    except Exception as exc:  # noqa: BLE001 - log and tear down on any socket failure
        logger.warning("User %s websocket error: %s", user.uuid, exc)
    finally:
        await user_ws_manager.disconnect(user.uuid, websocket)


@router.websocket("/ws/devices/{device_uuid}")
async def device_websocket(
    websocket: WebSocket,
    device_uuid: UUID,
    token: str = Query(..., description="Device access token (same JWT used for HTTP)"),
) -> None:
    device = await _authenticate_ws_device(device_uuid, token)
    if device is None:
        await websocket.close(code=4401)
        return

    await device_ws_manager.connect(device_uuid, websocket)
    await websocket.send_json({"type": "connected", "device_uuid": str(device_uuid), "at": utcnow().isoformat()})
    try:
        while True:
            # The server only pushes to cameras; inbound frames are heartbeats/acks we drain.
            await websocket.receive_text()
    except WebSocketDisconnect:
        pass
    except Exception as exc:  # noqa: BLE001 - log and tear down on any socket failure
        logger.warning("Device %s websocket error: %s", device_uuid, exc)
    finally:
        await device_ws_manager.disconnect(device_uuid, websocket)
