from __future__ import annotations

from dataclasses import dataclass
from datetime import timedelta
from uuid import UUID

from sqlalchemy import delete, func, select
from sqlalchemy.ext.asyncio import AsyncSession
from sqlalchemy.orm import selectinload

from app.config import settings
from app.core.exceptions import ApiException
from app.core.security import (
    create_access_token,
    generate_refresh_token,
    get_password_hash,
    hash_token,
    verify_password,
)
from app.database import utcnow
from app.models.user import User, UserSession
from app.schemas.auth import TokenBundleResponse, UserAuthResponse, UserLoginRequest, UserRead, UserRegisterRequest, UserSessionRead


@dataclass(slots=True)
class _IssuedTokens:
    session_uuid: UUID
    access_token: str
    refresh_token: str
    access_expires_in: int
    refresh_expires_in: int


class AuthService:
    async def register_user(self, session: AsyncSession, payload: UserRegisterRequest) -> UserAuthResponse:
        username = payload.username.strip()
        await self._ensure_username_available(session, username)

        user = User(
            username=username,
            password_hash=get_password_hash(payload.password),
            role="user",
            is_active=True,
        )
        session.add(user)
        await session.flush()

        tokens = await self._issue_user_tokens(session, user)
        await session.commit()

        return UserAuthResponse(
            user=UserRead.model_validate(user),
            session_uuid=tokens.session_uuid,
            access_token=tokens.access_token,
            refresh_token=tokens.refresh_token,
            access_expires_in=tokens.access_expires_in,
            refresh_expires_in=tokens.refresh_expires_in,
        )

    async def login_user(self, session: AsyncSession, payload: UserLoginRequest) -> UserAuthResponse:
        user = await self._get_user_by_username(session, payload.username.strip())
        if user is None or not verify_password(payload.password, user.password_hash):
            raise ApiException(status_code=401, message="Invalid username or password")
        if not user.is_active:
            raise ApiException(status_code=403, message="User account is disabled")

        tokens = await self._issue_user_tokens(session, user)
        await session.commit()

        return UserAuthResponse(
            user=UserRead.model_validate(user),
            session_uuid=tokens.session_uuid,
            access_token=tokens.access_token,
            refresh_token=tokens.refresh_token,
            access_expires_in=tokens.access_expires_in,
            refresh_expires_in=tokens.refresh_expires_in,
        )

    async def refresh_user_tokens(self, session: AsyncSession, refresh_token: str) -> TokenBundleResponse:
        session_row = await self._get_user_session(session, refresh_token)
        if session_row is None or session_row.expires_at <= utcnow():
            raise ApiException(status_code=401, message="Refresh token is invalid or expired")

        user = session_row.user
        if not user.is_active:
            raise ApiException(status_code=403, message="User account is disabled")

        await session.delete(session_row)
        tokens = await self._issue_user_tokens(session, user)
        await session.commit()

        return TokenBundleResponse(
            session_uuid=tokens.session_uuid,
            access_token=tokens.access_token,
            refresh_token=tokens.refresh_token,
            access_expires_in=tokens.access_expires_in,
            refresh_expires_in=tokens.refresh_expires_in,
        )

    async def logout_user(self, session: AsyncSession, refresh_token: str) -> None:
        token_hash = hash_token(refresh_token)
        await session.execute(delete(UserSession).where(UserSession.refresh_token_hash == token_hash))
        await session.commit()

    async def list_user_sessions(
        self,
        session: AsyncSession,
        user: User,
        current_session_uuid: UUID,
    ) -> list[UserSessionRead]:
        stmt = (
            select(UserSession)
            .where(UserSession.user_uuid == user.uuid)
            .order_by(UserSession.created_at.desc())
        )
        rows = (await session.execute(stmt)).scalars().all()
        return [
            UserSessionRead.model_validate(item).model_copy(update={"is_current": item.uuid == current_session_uuid})
            for item in rows
        ]

    async def update_theme(self, session: AsyncSession, user: User, theme: str) -> UserRead:
        user.theme = theme
        await session.commit()
        await session.refresh(user)
        return UserRead.model_validate(user)

    async def revoke_user_session(self, session: AsyncSession, user: User, session_uuid: UUID) -> None:
        stmt = select(UserSession).where(
            UserSession.uuid == session_uuid,
            UserSession.user_uuid == user.uuid,
        )
        session_row = (await session.execute(stmt)).scalar_one_or_none()
        if session_row is None:
            raise ApiException(status_code=404, message="User session not found")

        await session.delete(session_row)
        await session.commit()

    async def revoke_other_user_sessions(self, session: AsyncSession, user: User, current_session_uuid: UUID) -> int:
        current_stmt = select(UserSession.uuid).where(
            UserSession.uuid == current_session_uuid,
            UserSession.user_uuid == user.uuid,
        )
        current_exists = (await session.execute(current_stmt)).scalar_one_or_none()
        if current_exists is None:
            raise ApiException(status_code=404, message="Current user session not found")

        delete_stmt = delete(UserSession).where(
            UserSession.user_uuid == user.uuid,
            UserSession.uuid != current_session_uuid,
        )
        result = await session.execute(delete_stmt)
        await session.commit()
        return result.rowcount or 0

    async def _ensure_username_available(self, session: AsyncSession, username: str) -> None:
        existing = await self._get_user_by_username(session, username)
        if existing is not None:
            raise ApiException(status_code=409, message="Username is already taken")

    async def _get_user_by_username(self, session: AsyncSession, username: str) -> User | None:
        stmt = select(User).where(func.lower(User.username) == username.lower())
        return (await session.execute(stmt)).scalar_one_or_none()

    async def _get_user_session(self, session: AsyncSession, refresh_token: str) -> UserSession | None:
        stmt = (
            select(UserSession)
            .options(selectinload(UserSession.user))
            .where(UserSession.refresh_token_hash == hash_token(refresh_token))
        )
        return (await session.execute(stmt)).scalar_one_or_none()

    async def _issue_user_tokens(self, session: AsyncSession, user: User) -> _IssuedTokens:
        refresh_token = generate_refresh_token()
        refresh_expires_at = utcnow() + timedelta(days=settings.refresh_token_expire_days)
        user_session = UserSession(
            user_uuid=user.uuid,
            refresh_token_hash=hash_token(refresh_token),
            expires_at=refresh_expires_at,
        )
        session.add(user_session)
        await session.flush()

        access_token = create_access_token(
            subject=str(user.uuid),
            scope="user",
            expires_minutes=settings.access_token_expire_minutes,
            extra_claims={
                "role": user.role,
                "username": user.username,
                "session_uuid": str(user_session.uuid),
            },
        )

        return _IssuedTokens(
            session_uuid=user_session.uuid,
            access_token=access_token,
            refresh_token=refresh_token,
            access_expires_in=settings.access_token_expire_minutes * 60,
            refresh_expires_in=settings.refresh_token_expire_days * 24 * 60 * 60,
        )


auth_service = AuthService()
