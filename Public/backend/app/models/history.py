from __future__ import annotations

from datetime import datetime
from decimal import Decimal
from typing import TYPE_CHECKING, Any
from uuid import UUID

from sqlalchemy import BigInteger, CheckConstraint, DateTime, ForeignKey, Index, Integer, Numeric, String, func, text
from sqlalchemy.dialects.postgresql import JSONB
from sqlalchemy.dialects.postgresql import UUID as PGUUID
from sqlalchemy.orm import Mapped, mapped_column, relationship

from app.database import Base, utcnow

if TYPE_CHECKING:
    from app.models.device import Device


class AirSensorData(Base):
    __tablename__ = "airsensor_data"
    __table_args__ = (
        Index("ix_airsensor_data_device_timestamp", "device_uuid", "timestamp"),
    )

    id: Mapped[int] = mapped_column(BigInteger, primary_key=True, autoincrement=True)
    device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        nullable=False,
    )
    timestamp: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )
    temperature: Mapped[Decimal | None] = mapped_column(Numeric(5, 2), nullable=True)
    humidity: Mapped[Decimal | None] = mapped_column(Numeric(5, 2), nullable=True)
    pressure: Mapped[Decimal | None] = mapped_column(Numeric(8, 2), nullable=True)
    co2_ppm: Mapped[int | None] = mapped_column(Integer, nullable=True)
    gas_level: Mapped[Decimal | None] = mapped_column(Numeric(8, 2), nullable=True)
    vbat: Mapped[Decimal | None] = mapped_column(Numeric(6, 3), nullable=True)
    rssi: Mapped[int | None] = mapped_column(Integer, nullable=True)
    payload: Mapped[dict[str, Any]] = mapped_column(
        JSONB,
        nullable=False,
        default=dict,
        server_default=text("'{}'::jsonb"),
    )

    device: Mapped["Device"] = relationship(back_populates="airsensor_data")


class ImpactEvent(Base):
    __tablename__ = "impact_events"
    __table_args__ = (
        CheckConstraint("severity IN ('light', 'strong')", name="impact_event_severity"),
        Index("ix_impact_events_device_timestamp", "device_uuid", "timestamp"),
    )

    id: Mapped[int] = mapped_column(BigInteger, primary_key=True, autoincrement=True)
    device_uuid: Mapped[UUID] = mapped_column(
        PGUUID(as_uuid=True),
        ForeignKey("devices.uuid", ondelete="CASCADE"),
        nullable=False,
    )
    timestamp: Mapped[datetime] = mapped_column(
        DateTime(timezone=True),
        nullable=False,
        default=utcnow,
        server_default=func.now(),
    )
    acceleration: Mapped[Decimal] = mapped_column(Numeric(10, 4), nullable=False)
    severity: Mapped[str] = mapped_column(String(16), nullable=False)
    vbat: Mapped[Decimal | None] = mapped_column(Numeric(6, 3), nullable=True)
    payload: Mapped[dict[str, Any]] = mapped_column(
        JSONB,
        nullable=False,
        default=dict,
        server_default=text("'{}'::jsonb"),
    )

    device: Mapped["Device"] = relationship(back_populates="impact_events")
