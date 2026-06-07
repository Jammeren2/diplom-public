from __future__ import annotations

from datetime import datetime
from typing import TYPE_CHECKING, Any
from uuid import UUID

from sqlalchemy import (
    BigInteger,
    Boolean,
    CheckConstraint,
    DateTime,
    ForeignKey,
    Index,
    Integer,
    String,
    UniqueConstraint,
    func,
    text,
)
from sqlalchemy.dialects.postgresql import JSONB
from sqlalchemy.dialects.postgresql import UUID as PGUUID
from sqlalchemy.orm import Mapped, mapped_column, relationship

from app.database import Base, utcnow

if TYPE_CHECKING:
    from app.models.device import Device


class IRCommand(Base):
    """Queued infrared command for an IRController device (HTTP polling delivery)."""

    __tablename__ = "ir_commands"
    __table_args__ = (
        CheckConstraint("command IN ('on', 'off', 'set_temp')", name="ir_command_action"),
        CheckConstraint("status IN ('pending', 'delivered')", name="ir_command_status"),
        Index("ix_ir_commands_device_status", "device_uuid", "status"),
    )

    id: Mapped[int] = mapped_column(BigInteger, primary_key=True, autoincrement=True)
    device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        nullable=False,
    )
    command: Mapped[str] = mapped_column(String(16), nullable=False)
    temperature: Mapped[int | None] = mapped_column(Integer, nullable=True)
    status: Mapped[str] = mapped_column(String(16), nullable=False, server_default=text("'pending'"))
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )
    delivered_at: Mapped[datetime | None] = mapped_column(DateTime(timezone=True), nullable=True)
    payload: Mapped[dict[str, Any]] = mapped_column(
        JSONB,
        nullable=False,
        default=dict,
        server_default=text("'{}'::jsonb"),
    )

    device: Mapped["Device"] = relationship(back_populates="ir_commands")


class DeviceLink(Base):
    """Interaction rule: when ``source`` device raises an alarm, the ``target`` device performs ``action``."""

    __tablename__ = "device_links"
    __table_args__ = (
        UniqueConstraint("source_device_uuid", "target_device_uuid", "action", name="uq_device_links_source_target_action"),
        Index("ix_device_links_source", "source_device_uuid"),
        Index("ix_device_links_target", "target_device_uuid"),
    )

    id: Mapped[int] = mapped_column(BigInteger, primary_key=True, autoincrement=True)
    source_device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        nullable=False,
    )
    target_device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        nullable=False,
    )
    action: Mapped[str] = mapped_column(String(32), nullable=False, server_default=text("'capture_photo'"))
    trigger_event: Mapped[str] = mapped_column(String(32), nullable=False, server_default=text("'any'"))
    is_enabled: Mapped[bool] = mapped_column(Boolean, nullable=False, server_default=text("true"))
    created_at: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )
