from __future__ import annotations

from typing import Generic, Literal, TypeVar

from pydantic import BaseModel, Field

ApiStatus = Literal["ok", "error", "info", "warning"]
T = TypeVar("T")


class ApiResponse(BaseModel, Generic[T]):
    status: ApiStatus = Field(..., description="Result status: ok, error, info, or warning")
    message: str = Field(..., description="Human-readable result message")
    data: T | None = Field(default=None, description="Response payload")


class HealthPayload(BaseModel):
    service: str
    version: str
