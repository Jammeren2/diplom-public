from __future__ import annotations

from dataclasses import dataclass
from uuid import UUID

from fastapi import Depends
from fastapi.security import HTTPAuthorizationCredentials, HTTPBearer
from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession
from sqlalchemy.orm import selectinload

from app.core.exceptions import ApiException
from app.core.security import decode_access_token
from app.database import get_async_session
from app.models.device import Device
from app.models.user import User

bearer_scheme = HTTPBearer(auto_error=False)


@dataclass(slots=True)
class AuthContext:
    kind: str
    user: User | None = None
    device: Device | None = None
    session_uuid: UUID | None = None


async def get_db_session(session: AsyncSession = Depends(get_async_session)) -> AsyncSession:
    return session


async def get_bearer_token(
    credentials: HTTPAuthorizationCredentials | None = Depends(bearer_scheme),
) -> str:
    if credentials is None or credentials.scheme.lower() != "bearer":
        raise ApiException(status_code=401, message="Missing bearer token")
    return credentials.credentials


async def get_auth_context(
    session: AsyncSession = Depends(get_db_session),
    token: str = Depends(get_bearer_token),
) -> AuthContext:
    claims = decode_access_token(token)
    subject = claims.get("sub")
    scope = claims.get("scope")

    if not subject or scope not in {"user", "device"}:
        raise ApiException(status_code=401, message="Invalid access token")

    if scope == "user":
        session_uuid = claims.get("session_uuid")
        if not session_uuid:
            raise ApiException(status_code=401, message="Invalid user session token")
        user = await session.get(User, UUID(subject))
        if user is None or not user.is_active:
            raise ApiException(status_code=401, message="User session is not active")
        return AuthContext(kind="user", user=user, session_uuid=UUID(session_uuid))

    stmt = (
        select(Device)
        .options(selectinload(Device.device_type))
        .where(Device.uuid == UUID(subject))
    )
    device = (await session.execute(stmt)).scalar_one_or_none()
    if device is None or not device.is_authorized:
        raise ApiException(status_code=401, message="Device session is not active")
    return AuthContext(kind="device", device=device)


async def get_current_user(context: AuthContext = Depends(get_auth_context)) -> User:
    if context.user is None:
        raise ApiException(status_code=403, message="User access token required")
    return context.user


async def get_current_device(context: AuthContext = Depends(get_auth_context)) -> Device:
    if context.device is None:
        raise ApiException(status_code=403, message="Device access token required")
    return context.device
