from __future__ import annotations

from datetime import datetime
from decimal import Decimal
from typing import TYPE_CHECKING
from uuid import UUID, uuid4

from sqlalchemy import DateTime, ForeignKey, Numeric, String, Text, UniqueConstraint, func
from sqlalchemy.dialects.postgresql import UUID as PGUUID
from sqlalchemy.orm import Mapped, mapped_column, relationship

from app.database import Base, utcnow

if TYPE_CHECKING:
    from app.models.device import Device
    from app.models.user import User


class SiteObject(Base):
    """A physical site/building owned by a user (e.g. "Дом", "Склад №3")."""

    __tablename__ = "site_objects"

    uuid: Mapped[UUID] = mapped_column(PGUUID(as_uuid=True), primary_key=True, default=uuid4)
    owner_user_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("users.uuid", ondelete="CASCADE"),
        nullable=False,
        index=True,
    )
    name: Mapped[str] = mapped_column(String(128), nullable=False)
    description: Mapped[str | None] = mapped_column(Text, nullable=True)
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )

    owner: Mapped["User"] = relationship()
    rooms: Mapped[list["Room"]] = relationship(
        back_populates="site_object",
        cascade="all, delete-orphan",
        order_by="Room.created_at",
    )


class Room(Base):
    """A room/zone inside a site object. May carry an uploaded floor-plan image."""

    __tablename__ = "rooms"

    uuid: Mapped[UUID] = mapped_column(PGUUID(as_uuid=True), primary_key=True, default=uuid4)
    object_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("site_objects.uuid", ondelete="CASCADE"),
        nullable=False,
        index=True,
    )
    name: Mapped[str] = mapped_column(String(128), nullable=False)
    plan_image_path: Mapped[str | None] = mapped_column(String(512), nullable=True)
    plan_mime_type: Mapped[str | None] = mapped_column(String(100), nullable=True)
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )

    site_object: Mapped["SiteObject"] = relationship(back_populates="rooms")
    placements: Mapped[list["DevicePlacement"]] = relationship(
        back_populates="room",
        cascade="all, delete-orphan",
        order_by="DevicePlacement.created_at",
    )


class DevicePlacement(Base):
    """Pins a device to a point (pos_x, pos_y as 0..1 fractions) on a room's plan."""

    __tablename__ = "device_placements"
    __table_args__ = (
        UniqueConstraint("device_uuid", name="uq_device_placements_device"),
    )

    uuid: Mapped[UUID] = mapped_column(PGUUID(as_uuid=True), primary_key=True, default=uuid4)
    room_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("rooms.uuid", ondelete="CASCADE"),
        nullable=False,
        index=True,
    )
    device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        nullable=False,
        index=True,
    )
    pos_x: Mapped[Decimal] = mapped_column(Numeric(7, 5), nullable=False)
    pos_y: Mapped[Decimal] = mapped_column(Numeric(7, 5), nullable=False)
    label: Mapped[str | None] = mapped_column(String(128), nullable=True)
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )

    room: Mapped["Room"] = relationship(back_populates="placements")
    device: Mapped["Device"] = relationship(back_populates="placement")
