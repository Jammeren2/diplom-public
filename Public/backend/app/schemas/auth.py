from __future__ import annotations

from datetime import datetime
from typing import Literal
from uuid import UUID

from pydantic import BaseModel, ConfigDict, Field

ThemeName = Literal["dark", "light", "sand", "indigo"]


class UserRegisterRequest(BaseModel):
    username: str = Field(..., min_length=3, max_length=64, description="Unique username for dashboard login")
    password: str = Field(..., min_length=8, max_length=128, description="Plain password to be hashed on the backend")


class UserLoginRequest(BaseModel):
    username: str = Field(..., min_length=3, max_length=64, description="Dashboard username")
    password: str = Field(..., min_length=8, max_length=128, description="Dashboard password")


class RefreshTokenRequest(BaseModel):
    refresh_token: str = Field(..., min_length=16, description="Opaque refresh token received during login")


class CurrentSessionRequest(BaseModel):
    session_uuid: UUID = Field(..., description="Identifier of the current user session")


class UserRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    uuid: UUID
    username: str
    role: str
    theme: str = "dark"
    is_active: bool
    created_at: datetime


class ThemeUpdateRequest(BaseModel):
    theme: ThemeName = Field(..., description="Dashboard colour theme")


class TokenBundleResponse(BaseModel):
    session_uuid: UUID
    access_token: str
    refresh_token: str
    token_type: str = "bearer"
    access_expires_in: int
    refresh_expires_in: int


class UserAuthResponse(TokenBundleResponse):
    user: UserRead


class UserSessionRead(BaseModel):
    model_config = ConfigDict(from_attributes=True)

    uuid: UUID
    created_at: datetime
    expires_at: datetime
    is_current: bool = False
