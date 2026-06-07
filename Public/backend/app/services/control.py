from __future__ import annotations

import logging
from uuid import UUID

from sqlalchemy import select, update
from sqlalchemy.ext.asyncio import AsyncSession
from sqlalchemy.orm import selectinload

from app.core.exceptions import ApiException
from app.database import utcnow
from app.models.control import DeviceLink, IRCommand
from app.models.device import Device
from app.models.history import LeakEvent, MotionPhoto
from app.models.user import User
from app.schemas.control import (
    DeviceLinkCreate,
    DeviceLinkDetail,
    DeviceLinkRead,
    DeviceLinkUpdate,
    IRCommandCreate,
    IRCommandRead,
)
from app.schemas.telemetry import LeakEventRead, MotionPhotoRead
from app.services.devices import IR_DEVICE_TYPE, MOTION_DEVICE_TYPE, device_service
from app.services.ws_manager import device_ws_manager

logger = logging.getLogger(__name__)


class ControlService:
    # ── IR command queue ──────────────────────────────────────────────────────
    async def enqueue_ir_command(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        payload: IRCommandCreate,
    ) -> IRCommandRead:
        device, _ = await device_service._get_user_device(session, user, device_uuid)
        if device.device_type.name != IR_DEVICE_TYPE:
            raise ApiException(status_code=400, message="Device is not an IR controller")

        command = IRCommand(
            device_uuid=device.uuid,
            command=payload.command,
            temperature=payload.temperature,
            status="pending",
            payload={"command": payload.command, "temperature": payload.temperature},
        )
        session.add(command)
        await session.commit()
        await session.refresh(command)
        return IRCommandRead.model_validate(command)

    async def claim_pending_ir_commands(self, session: AsyncSession, device: Device) -> list[IRCommandRead]:
        """Return pending commands for a device and atomically mark them delivered."""
        if device.device_type.name != IR_DEVICE_TYPE:
            raise ApiException(status_code=403, message="Endpoint is available only for IRController devices")

        stmt = (
            select(IRCommand)
            .where(IRCommand.device_uuid == device.uuid, IRCommand.status == "pending")
            .order_by(IRCommand.created_at.asc())
        )
        commands = (await session.execute(stmt)).scalars().all()
        if commands:
            now = utcnow()
            await session.execute(
                update(IRCommand)
                .where(IRCommand.id.in_([command.id for command in commands]))
                .values(status="delivered", delivered_at=now)
            )
            device.last_seen = now
            await session.commit()
            for command in commands:
                command.status = "delivered"
                command.delivered_at = now
        return [IRCommandRead.model_validate(command) for command in commands]

    async def list_ir_commands(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        limit: int,
    ) -> list[IRCommandRead]:
        device, _ = await device_service._get_user_device(session, user, device_uuid)
        stmt = (
            select(IRCommand)
            .where(IRCommand.device_uuid == device.uuid)
            .order_by(IRCommand.created_at.desc())
            .limit(limit)
        )
        rows = (await session.execute(stmt)).scalars().all()
        return [IRCommandRead.model_validate(command) for command in rows]

    # ── Device interaction links ──────────────────────────────────────────────
    async def create_link(
        self,
        session: AsyncSession,
        user: User,
        target_device_uuid: UUID,
        payload: DeviceLinkCreate,
    ) -> DeviceLinkRead:
        if payload.source_device_uuid == target_device_uuid:
            raise ApiException(status_code=400, message="A device cannot be linked to itself")

        target, _ = await device_service._get_user_device(session, user, target_device_uuid)
        source, _ = await device_service._get_user_device(session, user, payload.source_device_uuid)

        if target.device_type.name != MOTION_DEVICE_TYPE:
            raise ApiException(
                status_code=400,
                message="Only a MotionCamera can be a capture target",
            )

        existing = (
            await session.execute(
                select(DeviceLink).where(
                    DeviceLink.source_device_uuid == source.uuid,
                    DeviceLink.target_device_uuid == target.uuid,
                    DeviceLink.action == payload.action,
                )
            )
        ).scalar_one_or_none()
        if existing is not None:
            raise ApiException(status_code=409, message="This interaction link already exists")

        link = DeviceLink(
            source_device_uuid=source.uuid,
            target_device_uuid=target.uuid,
            action=payload.action,
            trigger_event=payload.trigger_event,
            is_enabled=payload.is_enabled,
        )
        session.add(link)
        await session.commit()
        await session.refresh(link)
        return DeviceLinkRead.model_validate(link)

    async def list_links_for_target(
        self,
        session: AsyncSession,
        user: User,
        target_device_uuid: UUID,
    ) -> list[DeviceLinkDetail]:
        await device_service._get_user_device(session, user, target_device_uuid)
        stmt = (
            select(DeviceLink)
            .where(DeviceLink.target_device_uuid == target_device_uuid)
            .order_by(DeviceLink.created_at.desc())
        )
        links = (await session.execute(stmt)).scalars().all()
        return await self._enrich_links(session, links)

    async def update_link(
        self,
        session: AsyncSession,
        user: User,
        target_device_uuid: UUID,
        link_id: int,
        payload: DeviceLinkUpdate,
    ) -> DeviceLinkRead:
        link = await self._get_owned_link(session, user, target_device_uuid, link_id)
        if payload.trigger_event is not None:
            link.trigger_event = payload.trigger_event
        if payload.is_enabled is not None:
            link.is_enabled = payload.is_enabled
        await session.commit()
        await session.refresh(link)
        return DeviceLinkRead.model_validate(link)

    async def delete_link(
        self,
        session: AsyncSession,
        user: User,
        target_device_uuid: UUID,
        link_id: int,
    ) -> None:
        link = await self._get_owned_link(session, user, target_device_uuid, link_id)
        await session.delete(link)
        await session.commit()

    # ── Alarm dispatch (called from telemetry) ────────────────────────────────
    async def dispatch_alarm(
        self,
        session: AsyncSession,
        source_device: Device,
        event_type: str,
    ) -> int:
        """Push a capture command to every camera linked to the alarm source over WebSocket."""
        stmt = select(DeviceLink).where(
            DeviceLink.source_device_uuid == source_device.uuid,
            DeviceLink.action == "capture_photo",
            DeviceLink.is_enabled.is_(True),
            DeviceLink.trigger_event.in_(["any", event_type]),
        )
        links = (await session.execute(stmt)).scalars().all()

        delivered = 0
        for link in links:
            message = {
                "type": "capture",
                "action": link.action,
                "reason": event_type,
                "source_device_uuid": str(source_device.uuid),
                "source_device_type": source_device.device_type.name,
                "issued_at": utcnow().isoformat(),
            }
            try:
                delivered += await device_ws_manager.send_to_device(link.target_device_uuid, message)
            except Exception as exc:  # noqa: BLE001 - never let dispatch break telemetry ingest
                logger.warning("Alarm dispatch to %s failed: %s", link.target_device_uuid, exc)
        if links:
            logger.info(
                "Alarm '%s' from %s dispatched to %d link(s), %d socket(s) reached",
                event_type,
                source_device.uuid,
                len(links),
                delivered,
            )
        return delivered

    # ── Motion photo / leak history (dashboard reads) ─────────────────────────
    async def list_motion_photos(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        limit: int,
    ) -> list[MotionPhotoRead]:
        await device_service._get_user_device(session, user, device_uuid)
        stmt = (
            select(MotionPhoto)
            .where(MotionPhoto.device_uuid == device_uuid)
            .order_by(MotionPhoto.timestamp.desc())
            .limit(limit)
        )
        rows = (await session.execute(stmt)).scalars().all()
        return [MotionPhotoRead.model_validate(row) for row in rows]

    async def get_owned_motion_photo(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        photo_id: int,
    ) -> MotionPhoto:
        await device_service._get_user_device(session, user, device_uuid)
        photo = (
            await session.execute(
                select(MotionPhoto).where(
                    MotionPhoto.id == photo_id,
                    MotionPhoto.device_uuid == device_uuid,
                )
            )
        ).scalar_one_or_none()
        if photo is None:
            raise ApiException(status_code=404, message="Photo not found")
        return photo

    async def list_leak_events(
        self,
        session: AsyncSession,
        user: User,
        device_uuid: UUID,
        limit: int,
    ) -> list[LeakEventRead]:
        await device_service._get_user_device(session, user, device_uuid)
        stmt = (
            select(LeakEvent)
            .where(LeakEvent.device_uuid == device_uuid)
            .order_by(LeakEvent.timestamp.desc())
            .limit(limit)
        )
        rows = (await session.execute(stmt)).scalars().all()
        return [LeakEventRead.model_validate(row) for row in rows]

    # ── Helpers ───────────────────────────────────────────────────────────────
    async def _get_owned_link(
        self,
        session: AsyncSession,
        user: User,
        target_device_uuid: UUID,
        link_id: int,
    ) -> DeviceLink:
        await device_service._get_user_device(session, user, target_device_uuid)
        link = (
            await session.execute(
                select(DeviceLink).where(
                    DeviceLink.id == link_id,
                    DeviceLink.target_device_uuid == target_device_uuid,
                )
            )
        ).scalar_one_or_none()
        if link is None:
            raise ApiException(status_code=404, message="Interaction link not found")
        return link

    async def _enrich_links(self, session: AsyncSession, links: list[DeviceLink]) -> list[DeviceLinkDetail]:
        if not links:
            return []
        device_uuids = {link.source_device_uuid for link in links} | {link.target_device_uuid for link in links}
        rows = (
            await session.execute(
                select(Device).options(selectinload(Device.device_type)).where(Device.uuid.in_(device_uuids))
            )
        ).scalars().all()
        by_uuid = {device.uuid: device for device in rows}

        result: list[DeviceLinkDetail] = []
        for link in links:
            source = by_uuid.get(link.source_device_uuid)
            target = by_uuid.get(link.target_device_uuid)
            result.append(
                DeviceLinkDetail(
                    id=link.id,
                    source_device_uuid=link.source_device_uuid,
                    target_device_uuid=link.target_device_uuid,
                    action=link.action,
                    trigger_event=link.trigger_event,
                    is_enabled=link.is_enabled,
                    created_at=link.created_at,
                    source_device_name=source.name if source else None,
                    source_device_type=source.device_type.name if source else None,
                    target_device_name=target.name if target else None,
                    target_device_type=target.device_type.name if target else None,
                )
            )
        return result


control_service = ControlService()
