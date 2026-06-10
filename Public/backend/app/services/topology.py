from __future__ import annotations

import os
import re
from decimal import Decimal
from typing import Any
from uuid import UUID

from sqlalchemy import delete, or_, select
from sqlalchemy.ext.asyncio import AsyncSession
from sqlalchemy.orm import selectinload

from app.config import settings
from app.core.exceptions import ApiException
from app.database import utcnow
from app.models.device import Device, UserDeviceAccess
from app.models.topology import DevicePlacement, Room, SiteObject
from app.models.user import User
from app.utils.storage import ensure_directory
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

_PLAN_MIME_EXTENSIONS = {
    "image/jpeg": ".jpg",
    "image/jpg": ".jpg",
    "image/png": ".png",
    "image/webp": ".webp",
    "image/svg+xml": ".svg",
}


class TopologyService:
    # ── Objects ───────────────────────────────────────────────────────────────
    async def list_objects(self, session: AsyncSession, user: User) -> list[ObjectListItem]:
        via_devices = (
            select(Room.object_uuid)
            .join(DevicePlacement, DevicePlacement.room_uuid == Room.uuid)
            .where(DevicePlacement.device_uuid.in_(self._accessible_devices(user)))
        )
        stmt = (
            select(SiteObject)
            .options(
                selectinload(SiteObject.owner),
                selectinload(SiteObject.rooms).selectinload(Room.placements),
            )
            .where(or_(SiteObject.owner_user_uuid == user.uuid, SiteObject.uuid.in_(via_devices)))
            .order_by(SiteObject.created_at.desc())
        )
        objects = (await session.execute(stmt)).scalars().unique().all()
        return [
            ObjectListItem(
                uuid=obj.uuid,
                name=obj.name,
                description=obj.description,
                is_owner=obj.owner_user_uuid == user.uuid,
                owner_username=obj.owner.username if obj.owner else None,
                room_count=len(obj.rooms),
                device_count=sum(len(room.placements) for room in obj.rooms),
                created_at=obj.created_at,
            )
            for obj in objects
        ]

    async def create_object(self, session: AsyncSession, user: User, payload: ObjectCreateRequest) -> ObjectListItem:
        obj = SiteObject(owner_user_uuid=user.uuid, name=payload.name.strip(), description=payload.description)
        session.add(obj)
        await session.commit()
        await session.refresh(obj)
        return ObjectListItem(
            uuid=obj.uuid,
            name=obj.name,
            description=obj.description,
            is_owner=True,
            owner_username=user.username,
            room_count=0,
            device_count=0,
            created_at=obj.created_at,
        )

    async def get_object_detail(self, session: AsyncSession, user: User, object_uuid: UUID) -> ObjectDetail:
        obj, is_owner = await self._get_viewable_object(session, user, object_uuid)
        accessible = await self._accessible_device_ids(session, user)

        rooms: list[RoomRead] = []
        for room in obj.rooms:
            placements: list[PlacementRead] = []
            for placement in room.placements:
                # Non-owners only see pins for devices they actually have access to.
                if not is_owner and placement.device_uuid not in accessible:
                    continue
                placements.append(self._serialize_placement(placement))
            rooms.append(
                RoomRead(
                    uuid=room.uuid,
                    object_uuid=room.object_uuid,
                    name=room.name,
                    has_plan=bool(room.plan_image_path),
                    created_at=room.created_at,
                    placements=placements,
                )
            )

        return ObjectDetail(
            uuid=obj.uuid,
            name=obj.name,
            description=obj.description,
            is_owner=is_owner,
            owner_username=obj.owner.username if obj.owner else None,
            created_at=obj.created_at,
            rooms=rooms,
        )

    async def update_object(
        self, session: AsyncSession, user: User, object_uuid: UUID, payload: ObjectUpdateRequest
    ) -> ObjectListItem:
        obj = await self._get_owned_object(session, user, object_uuid)
        if payload.name is not None:
            obj.name = payload.name.strip()
        if payload.description is not None:
            obj.description = payload.description
        await session.commit()
        await session.refresh(obj, ["rooms"])
        return ObjectListItem(
            uuid=obj.uuid,
            name=obj.name,
            description=obj.description,
            is_owner=True,
            owner_username=user.username,
            room_count=len(obj.rooms),
            device_count=0,
            created_at=obj.created_at,
        )

    async def delete_object(self, session: AsyncSession, user: User, object_uuid: UUID) -> None:
        obj = await self._get_owned_object(session, user, object_uuid)
        await session.delete(obj)
        await session.commit()

    # ── Rooms ─────────────────────────────────────────────────────────────────
    async def create_room(
        self, session: AsyncSession, user: User, object_uuid: UUID, payload: RoomCreateRequest
    ) -> RoomRead:
        await self._get_owned_object(session, user, object_uuid)
        room = Room(object_uuid=object_uuid, name=payload.name.strip())
        session.add(room)
        await session.commit()
        await session.refresh(room)
        return RoomRead(
            uuid=room.uuid,
            object_uuid=room.object_uuid,
            name=room.name,
            has_plan=False,
            created_at=room.created_at,
            placements=[],
        )

    async def update_room(
        self, session: AsyncSession, user: User, object_uuid: UUID, room_uuid: UUID, payload: RoomUpdateRequest
    ) -> RoomRead:
        room = await self._get_owned_room(session, user, object_uuid, room_uuid)
        if payload.name is not None:
            room.name = payload.name.strip()
        await session.commit()
        await session.refresh(room, ["placements"])
        return RoomRead(
            uuid=room.uuid,
            object_uuid=room.object_uuid,
            name=room.name,
            has_plan=bool(room.plan_image_path),
            created_at=room.created_at,
            placements=[self._serialize_placement(p) for p in room.placements],
        )

    async def delete_room(self, session: AsyncSession, user: User, object_uuid: UUID, room_uuid: UUID) -> None:
        room = await self._get_owned_room(session, user, object_uuid, room_uuid)
        await session.delete(room)
        await session.commit()

    async def save_room_plan(
        self,
        session: AsyncSession,
        user: User,
        object_uuid: UUID,
        room_uuid: UUID,
        *,
        image_bytes: bytes,
        content_type: str | None,
    ) -> RoomRead:
        room = await self._get_owned_room(session, user, object_uuid, room_uuid)
        mime = (content_type or "image/png").split(";")[0].strip().lower()
        extension = _PLAN_MIME_EXTENSIONS.get(mime)
        if extension is None:
            raise ApiException(status_code=400, message="Unsupported plan image type (use png/jpeg/webp/svg)")

        safe_uuid = re.sub(r"[^0-9a-fA-F-]", "", str(room_uuid))
        relative_path = os.path.join("plans", f"{safe_uuid}{extension}").replace("\\", "/")
        absolute_path = os.path.join(settings.photo_storage_dir, "plans", f"{safe_uuid}{extension}")
        ensure_directory(os.path.dirname(absolute_path))
        with open(absolute_path, "wb") as handle:
            handle.write(image_bytes)

        room.plan_image_path = relative_path
        room.plan_mime_type = mime
        await session.commit()
        await session.refresh(room, ["placements"])
        return RoomRead(
            uuid=room.uuid,
            object_uuid=room.object_uuid,
            name=room.name,
            has_plan=True,
            created_at=room.created_at,
            placements=[self._serialize_placement(p) for p in room.placements],
        )

    async def get_room_plan(
        self, session: AsyncSession, user: User, object_uuid: UUID, room_uuid: UUID
    ) -> tuple[str, str]:
        obj, _ = await self._get_viewable_object(session, user, object_uuid)
        room = next((item for item in obj.rooms if item.uuid == room_uuid), None)
        if room is None:
            raise ApiException(status_code=404, message="Room not found")
        if not room.plan_image_path:
            raise ApiException(status_code=404, message="Room has no plan image")
        absolute_path = os.path.join(settings.photo_storage_dir, room.plan_image_path.replace("/", os.sep))
        if not os.path.isfile(absolute_path):
            raise ApiException(status_code=404, message="Plan image is missing on the server")
        return absolute_path, room.plan_mime_type or "image/png"

    # ── Placements ────────────────────────────────────────────────────────────
    async def upsert_placement(
        self,
        session: AsyncSession,
        user: User,
        object_uuid: UUID,
        room_uuid: UUID,
        payload: PlacementUpsertRequest,
    ) -> PlacementRead:
        room = await self._get_owned_room(session, user, object_uuid, room_uuid)
        await self._ensure_device_access(session, user, payload.device_uuid)

        existing = (
            await session.execute(
                select(DevicePlacement).where(DevicePlacement.device_uuid == payload.device_uuid)
            )
        ).scalar_one_or_none()

        if existing is not None:
            # The device may already sit in another object — only its owner can move it.
            current_owner = await session.scalar(
                select(SiteObject.owner_user_uuid)
                .join(Room, Room.object_uuid == SiteObject.uuid)
                .where(Room.uuid == existing.room_uuid)
            )
            if current_owner is not None and current_owner != user.uuid:
                raise ApiException(status_code=409, message="Device is already placed in another user's object")
            existing.room_uuid = room.uuid
            existing.pos_x = Decimal(str(payload.pos_x))
            existing.pos_y = Decimal(str(payload.pos_y))
            existing.label = payload.label
            placement = existing
        else:
            placement = DevicePlacement(
                room_uuid=room.uuid,
                device_uuid=payload.device_uuid,
                pos_x=Decimal(str(payload.pos_x)),
                pos_y=Decimal(str(payload.pos_y)),
                label=payload.label,
            )
            session.add(placement)

        await session.commit()
        await session.refresh(placement, ["device"])
        if placement.device is not None:
            await session.refresh(placement.device, ["device_type"])
        return self._serialize_placement(placement)

    async def delete_placement(
        self, session: AsyncSession, user: User, object_uuid: UUID, room_uuid: UUID, device_uuid: UUID
    ) -> None:
        await self._get_owned_room(session, user, object_uuid, room_uuid)
        await session.execute(
            delete(DevicePlacement).where(
                DevicePlacement.room_uuid == room_uuid,
                DevicePlacement.device_uuid == device_uuid,
            )
        )
        await session.commit()

    async def list_placeable_devices(self, session: AsyncSession, user: User) -> list[PlaceableDevice]:
        stmt = (
            select(Device, UserDeviceAccess.access_level)
            .join(UserDeviceAccess, UserDeviceAccess.device_uuid == Device.uuid)
            .options(selectinload(Device.device_type), selectinload(Device.placement))
            .where(UserDeviceAccess.user_uuid == user.uuid)
            .order_by(Device.name)
        )
        rows = (await session.execute(stmt)).all()

        result: list[PlaceableDevice] = []
        for device, access_level in rows:
            placed_object_uuid = placed_object_name = placed_room_uuid = placed_room_name = None
            if device.placement is not None:
                location = await self._location_for_room(session, device.placement.room_uuid)
                if location is not None:
                    placed_object_uuid = location["object_uuid"]
                    placed_object_name = location["object_name"]
                    placed_room_uuid = location["room_uuid"]
                    placed_room_name = location["room_name"]
            result.append(
                PlaceableDevice(
                    uuid=device.uuid,
                    name=device.name,
                    device_type=device.device_type.name,
                    access_level=access_level,
                    placed_object_uuid=placed_object_uuid,
                    placed_object_name=placed_object_name,
                    placed_room_uuid=placed_room_uuid,
                    placed_room_name=placed_room_name,
                )
            )
        return result

    async def describe_device_location(self, session: AsyncSession, device_uuid: UUID) -> dict[str, Any] | None:
        """Resolve where a device is pinned, for enriching alert notifications."""
        row = (
            await session.execute(
                select(DevicePlacement, Room, SiteObject)
                .join(Room, Room.uuid == DevicePlacement.room_uuid)
                .join(SiteObject, SiteObject.uuid == Room.object_uuid)
                .where(DevicePlacement.device_uuid == device_uuid)
            )
        ).one_or_none()
        if row is None:
            return None
        placement, room, obj = row
        return {
            "object_uuid": str(obj.uuid),
            "object_name": obj.name,
            "room_uuid": str(room.uuid),
            "room_name": room.name,
            "label": placement.label,
            "pos_x": float(placement.pos_x),
            "pos_y": float(placement.pos_y),
        }

    # ── Helpers ───────────────────────────────────────────────────────────────
    def _accessible_devices(self, user: User):
        return (
            select(UserDeviceAccess.device_uuid)
            .where(UserDeviceAccess.user_uuid == user.uuid)
            .scalar_subquery()
        )

    async def _accessible_device_ids(self, session: AsyncSession, user: User) -> set[UUID]:
        rows = (
            await session.execute(
                select(UserDeviceAccess.device_uuid).where(UserDeviceAccess.user_uuid == user.uuid)
            )
        ).scalars().all()
        return set(rows)

    def _serialize_placement(self, placement: DevicePlacement) -> PlacementRead:
        # Read only already-loaded relationships to avoid implicit lazy loads in async.
        device = placement.__dict__.get("device")
        device_name = device.name if device is not None else None
        device_type_name = None
        if device is not None:
            device_type = device.__dict__.get("device_type")
            device_type_name = device_type.name if device_type is not None else None
        return PlacementRead(
            uuid=placement.uuid,
            room_uuid=placement.room_uuid,
            device_uuid=placement.device_uuid,
            device_name=device_name,
            device_type=device_type_name,
            pos_x=float(placement.pos_x),
            pos_y=float(placement.pos_y),
            label=placement.label,
        )

    async def _location_for_room(self, session: AsyncSession, room_uuid: UUID) -> dict[str, Any] | None:
        row = (
            await session.execute(
                select(Room, SiteObject)
                .join(SiteObject, SiteObject.uuid == Room.object_uuid)
                .where(Room.uuid == room_uuid)
            )
        ).one_or_none()
        if row is None:
            return None
        room, obj = row
        return {
            "object_uuid": obj.uuid,
            "object_name": obj.name,
            "room_uuid": room.uuid,
            "room_name": room.name,
        }

    async def _get_owned_object(self, session: AsyncSession, user: User, object_uuid: UUID) -> SiteObject:
        obj = (
            await session.execute(
                select(SiteObject)
                .options(selectinload(SiteObject.rooms))
                .where(SiteObject.uuid == object_uuid)
            )
        ).scalar_one_or_none()
        if obj is None:
            raise ApiException(status_code=404, message="Object not found")
        if obj.owner_user_uuid != user.uuid:
            raise ApiException(status_code=403, message="Only the object owner can modify it")
        return obj

    async def _get_owned_room(self, session: AsyncSession, user: User, object_uuid: UUID, room_uuid: UUID) -> Room:
        room = (
            await session.execute(
                select(Room)
                .options(
                    selectinload(Room.site_object),
                    selectinload(Room.placements)
                    .selectinload(DevicePlacement.device)
                    .selectinload(Device.device_type),
                )
                .where(Room.uuid == room_uuid, Room.object_uuid == object_uuid)
            )
        ).scalar_one_or_none()
        if room is None:
            raise ApiException(status_code=404, message="Room not found")
        if room.site_object.owner_user_uuid != user.uuid:
            raise ApiException(status_code=403, message="Only the object owner can modify it")
        return room

    async def _get_viewable_object(self, session: AsyncSession, user: User, object_uuid: UUID) -> tuple[SiteObject, bool]:
        obj = (
            await session.execute(
                select(SiteObject)
                .options(
                    selectinload(SiteObject.owner),
                    selectinload(SiteObject.rooms)
                    .selectinload(Room.placements)
                    .selectinload(DevicePlacement.device)
                    .selectinload(Device.device_type),
                )
                .where(SiteObject.uuid == object_uuid)
            )
        ).scalar_one_or_none()
        if obj is None:
            raise ApiException(status_code=404, message="Object not found")

        if obj.owner_user_uuid == user.uuid:
            return obj, True

        accessible = await self._accessible_device_ids(session, user)
        for room in obj.rooms:
            for placement in room.placements:
                if placement.device_uuid in accessible:
                    return obj, False
        raise ApiException(status_code=404, message="Object not found or access denied")

    async def _ensure_device_access(self, session: AsyncSession, user: User, device_uuid: UUID) -> str:
        access_level = await session.scalar(
            select(UserDeviceAccess.access_level).where(
                UserDeviceAccess.device_uuid == device_uuid,
                UserDeviceAccess.user_uuid == user.uuid,
            )
        )
        if access_level is None:
            raise ApiException(status_code=404, message="Device not found or access denied")
        return access_level


topology_service = TopologyService()
