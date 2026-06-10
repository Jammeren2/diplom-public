from __future__ import annotations

from datetime import datetime
from decimal import Decimal
from typing import TYPE_CHECKING, Any
from uuid import UUID, uuid4

from sqlalchemy import Boolean, CheckConstraint, DateTime, ForeignKey, Integer, Numeric, String, Text, func, text
from sqlalchemy.dialects.postgresql import JSONB
from sqlalchemy.dialects.postgresql import UUID as PGUUID
from sqlalchemy.orm import Mapped, mapped_column, relationship

from app.database import Base, utcnow

if TYPE_CHECKING:
    from app.models.control import IRCommand
    from app.models.history import AirSensorData, ImpactEvent, LeakEvent, MotionPhoto
    from app.models.topology import DevicePlacement
    from app.models.user import User


class DeviceType(Base):
    __tablename__ = "device_types"

    id: Mapped[int] = mapped_column(Integer, primary_key=True, autoincrement=True)
    name: Mapped[str] = mapped_column(String(64), nullable=False, unique=True, index=True)
    description: Mapped[str | None] = mapped_column(Text, nullable=True)

    devices: Mapped[list["Device"]] = relationship(back_populates="device_type")


class Device(Base):
    __tablename__ = "devices"

    uuid: Mapped[UUID] = mapped_column(PGUUID(as_uuid=True), primary_key=True, default=uuid4)
    name: Mapped[str] = mapped_column(String(128), nullable=False)
    type_id: Mapped[int] = mapped_column(
        ForeignKey("device_types.id", ondelete="RESTRICT"),
        nullable=False,
        index=True,
    )
    hardware_hash: Mapped[str] = mapped_column(String(128), nullable=False, unique=True, index=True)
    is_authorized: Mapped[bool] = mapped_column(
        Boolean,
        nullable=False,
        default=False,
        server_default=text("false"),
    )
    configuration: Mapped[dict[str, Any]] = mapped_column(
        JSONB,
        nullable=False,
        default=dict,
        server_default=text("'{}'::jsonb"),
    )
    registration_payload: Mapped[dict[str, Any]] = mapped_column(
        JSONB,
        nullable=False,
        default=dict,
        server_default=text("'{}'::jsonb"),
    )
    last_status_payload: Mapped[dict[str, Any]] = mapped_column(
        JSONB,
        nullable=False,
        default=dict,
        server_default=text("'{}'::jsonb"),
    )
    battery_level: Mapped[Decimal | None] = mapped_column(Numeric(5, 2), nullable=True)
    last_seen: Mapped[datetime | None] = mapped_column(DateTime(timezone=True), nullable=True, index=True)
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )

    device_type: Mapped["DeviceType"] = relationship(back_populates="devices")
    access_entries: Mapped[list["UserDeviceAccess"]] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
    )
    airsensor_data: Mapped[list["AirSensorData"]] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
    )
    impact_events: Mapped[list["ImpactEvent"]] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
    )
    motion_photos: Mapped[list["MotionPhoto"]] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
    )
    leak_events: Mapped[list["LeakEvent"]] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
    )
    ir_commands: Mapped[list["IRCommand"]] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
    )
    placement: Mapped["DevicePlacement | None"] = relationship(
        back_populates="device",
        cascade="all, delete-orphan",
        passive_deletes=True,
        uselist=False,
    )


class UserDeviceAccess(Base):
    __tablename__ = "user_device_access"
    __table_args__ = (
        CheckConstraint(
            "access_level IN ('owner', 'viewer')",
            name="user_device_access_level",
        ),
    )

    user_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("users.uuid", ondelete="CASCADE"),
        primary_key=True,
        nullable=False,
    )
    device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        primary_key=True,
        nullable=False,
        index=True,
    )
    access_level: Mapped[str] = mapped_column(String(16), nullable=False, server_default="viewer")
    granted_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )

    user: Mapped["User"] = relationship(back_populates="device_accesses")
    device: Mapped["Device"] = relationship(back_populates="access_entries")
