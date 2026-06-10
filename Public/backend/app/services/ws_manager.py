from __future__ import annotations

import asyncio
import logging
from collections import defaultdict
from typing import Any, Iterable
from uuid import UUID

from fastapi import WebSocket

logger = logging.getLogger(__name__)


class DeviceConnectionManager:
    """Tracks live WebSocket connections per device so the server can push commands.

    Used for alarm-driven camera capture: when an alarm telemetry arrives, the server
    pushes a ``capture`` message to every connected camera linked to the alarm source.
    A device may have more than one socket open (e.g. during a reconnect), so each
    device maps to a set of sockets.
    """

    def __init__(self) -> None:
        self._connections: dict[UUID, set[WebSocket]] = defaultdict(set)
        self._lock = asyncio.Lock()

    async def connect(self, device_uuid: UUID, websocket: WebSocket) -> None:
        await websocket.accept()
        async with self._lock:
            self._connections[device_uuid].add(websocket)
        logger.info("Device %s websocket connected (%d open)", device_uuid, len(self._connections[device_uuid]))

    async def disconnect(self, device_uuid: UUID, websocket: WebSocket) -> None:
        async with self._lock:
            sockets = self._connections.get(device_uuid)
            if sockets is not None:
                sockets.discard(websocket)
                if not sockets:
                    self._connections.pop(device_uuid, None)

    def is_connected(self, device_uuid: UUID) -> bool:
        return bool(self._connections.get(device_uuid))

    async def send_to_device(self, device_uuid: UUID, message: dict[str, Any]) -> int:
        """Send a JSON message to every live socket of a device. Returns the count delivered."""
        async with self._lock:
            sockets = list(self._connections.get(device_uuid, set()))

        delivered = 0
        for websocket in sockets:
            try:
                await websocket.send_json(message)
                delivered += 1
            except Exception as exc:  # noqa: BLE001 - socket may have died between checks
                logger.warning("Failed to push to device %s: %s", device_uuid, exc)
                await self.disconnect(device_uuid, websocket)
        return delivered


device_ws_manager = DeviceConnectionManager()


class UserConnectionManager:
    """Tracks live browser WebSocket connections per user so the server can push events.

    Used for instant impact notifications: when an impact event arrives, the server
    pushes a ``impact`` message to every browser tab opened by a user who has access
    to the source device. A user may have more than one tab open, so each user maps
    to a set of sockets.
    """

    def __init__(self) -> None:
        self._connections: dict[UUID, set[WebSocket]] = defaultdict(set)
        self._lock = asyncio.Lock()

    async def connect(self, user_uuid: UUID, websocket: WebSocket) -> None:
        await websocket.accept()
        async with self._lock:
            self._connections[user_uuid].add(websocket)
        logger.info("User %s websocket connected (%d open)", user_uuid, len(self._connections[user_uuid]))

    async def disconnect(self, user_uuid: UUID, websocket: WebSocket) -> None:
        async with self._lock:
            sockets = self._connections.get(user_uuid)
            if sockets is not None:
                sockets.discard(websocket)
                if not sockets:
                    self._connections.pop(user_uuid, None)

    def is_connected(self, user_uuid: UUID) -> bool:
        return bool(self._connections.get(user_uuid))

    async def send_to_user(self, user_uuid: UUID, message: dict[str, Any]) -> int:
        """Send a JSON message to every live socket of a user. Returns the count delivered."""
        async with self._lock:
            sockets = list(self._connections.get(user_uuid, set()))

        delivered = 0
        for websocket in sockets:
            try:
                await websocket.send_json(message)
                delivered += 1
            except Exception as exc:  # noqa: BLE001 - socket may have died between checks
                logger.warning("Failed to push to user %s: %s", user_uuid, exc)
                await self.disconnect(user_uuid, websocket)
        return delivered

    async def broadcast_all(self, user_uuids: Iterable[UUID], message: dict[str, Any]) -> int:
        """Fan a JSON message out to several users. Returns the total sockets delivered to."""
        delivered = 0
        for user_uuid in set(user_uuids):
            delivered += await self.send_to_user(user_uuid, message)
        return delivered


user_ws_manager = UserConnectionManager()
