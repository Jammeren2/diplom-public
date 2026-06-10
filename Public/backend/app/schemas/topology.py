from __future__ import annotations

from datetime import datetime
from uuid import UUID

from pydantic import BaseModel, ConfigDict, Field


class ObjectCreateRequest(BaseModel):
    name: str = Field(..., min_length=1, max_length=128)
    description: str | None = Field(None, max_length=2000)


class ObjectUpdateRequest(BaseModel):
    name: str | None = Field(None, min_length=1, max_length=128)
    description: str | None = Field(None, max_length=2000)


class RoomCreateRequest(BaseModel):
    name: str = Field(..., min_length=1, max_length=128)


class RoomUpdateRequest(BaseModel):
    name: str | None = Field(None, min_length=1, max_length=128)


class PlacementUpsertRequest(BaseModel):
    device_uuid: UUID = Field(..., description="Device to pin onto the room plan")
    pos_x: float = Field(..., ge=0, le=1, description="Horizontal position as a 0..1 fraction of the plan width")
    pos_y: float = Field(..., ge=0, le=1, description="Vertical position as a 0..1 fraction of the plan height")
    label: str | None = Field(None, max_length=128, description="Optional human note, e.g. «у окна»")


class PlacementRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    uuid: UUID
    room_uuid: UUID
    device_uuid: UUID
    device_name: str | None = None
    device_type: str | None = None
    pos_x: float
    pos_y: float
    label: str | None = None


class RoomRead(BaseModel):
    uuid: UUID
    object_uuid: UUID
    name: str
    has_plan: bool = False
    created_at: datetime
    placements: list[PlacementRead] = Field(default_factory=list)


class ObjectListItem(BaseModel):
    uuid: UUID
    name: str
    description: str | None = None
    is_owner: bool
    owner_username: str | None = None
    room_count: int = 0
    device_count: int = 0
    created_at: datetime


class ObjectDetail(BaseModel):
    uuid: UUID
    name: str
    description: str | None = None
    is_owner: bool
    owner_username: str | None = None
    created_at: datetime
    rooms: list[RoomRead] = Field(default_factory=list)


class PlaceableDevice(BaseModel):
    """A device the current user may pin onto a plan, with its current placement if any."""

    uuid: UUID
    name: str
    device_type: str
    access_level: str
    placed_object_uuid: UUID | None = None
    placed_object_name: str | None = None
    placed_room_uuid: UUID | None = None
    placed_room_name: str | None = None
