from __future__ import annotations

from datetime import datetime
from typing import Any, Literal
from uuid import UUID

from pydantic import BaseModel, ConfigDict, Field, model_validator


class IRCommandCreate(BaseModel):
    command: Literal["on", "off", "set_temp"] = Field(..., description="IR action to perform")
    temperature: int | None = Field(
        None,
        ge=16,
        le=30,
        description="Target temperature in Celsius (required when command is set_temp)",
    )

    @model_validator(mode="after")
    def validate_temperature(self) -> "IRCommandCreate":
        if self.command == "set_temp" and self.temperature is None:
            raise ValueError("temperature is required when command is set_temp")
        return self


class IRCommandRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    id: int
    device_uuid: UUID
    command: str
    temperature: int | None
    status: str
    created_at: datetime
    delivered_at: datetime | None


class IRCommandAck(BaseModel):
    command_ids: list[int] = Field(..., min_length=1, description="IDs of commands the device has executed")


class DeviceLinkCreate(BaseModel):
    source_device_uuid: UUID = Field(..., description="Device whose alarm triggers the action (e.g. impact or leak sensor)")
    action: Literal["capture_photo"] = Field("capture_photo", description="Action the target device performs")
    trigger_event: str = Field(
        "any",
        max_length=32,
        description="Which alarm event activates the link: 'any', 'impact', 'leak', 'temp_high', ...",
    )
    is_enabled: bool = Field(True, description="Whether the link is active")


class DeviceLinkUpdate(BaseModel):
    trigger_event: str | None = Field(None, max_length=32)
    is_enabled: bool | None = Field(None)

    @model_validator(mode="after")
    def validate_payload(self) -> "DeviceLinkUpdate":
        if self.trigger_event is None and self.is_enabled is None:
            raise ValueError("At least one field must be provided")
        return self


class DeviceLinkRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    id: int
    source_device_uuid: UUID
    target_device_uuid: UUID
    action: str
    trigger_event: str
    is_enabled: bool
    created_at: datetime


class DeviceLinkDetail(DeviceLinkRead):
    source_device_name: str | None = None
    source_device_type: str | None = None
    target_device_name: str | None = None
    target_device_type: str | None = None
