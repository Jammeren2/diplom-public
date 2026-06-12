from __future__ import annotations

from uuid import UUID

from fastapi import APIRouter, Depends, Request, status
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.deps import AuthContext, get_auth_context, get_current_user, get_db_session
from app.config import settings
from app.core.ratelimit import limiter
from app.schemas.auth import (
    CurrentSessionRequest,
    RefreshTokenRequest,
    ThemeUpdateRequest,
    TokenBundleResponse,
    UserAuthResponse,
    UserLoginRequest,
    UserRead,
    UserRegisterRequest,
    UserSessionRead,
)
from app.schemas.common import ApiResponse
from app.services.auth import auth_service
from app.utils.responses import api_response

router = APIRouter()


@router.post(
    "/register",
    response_model=ApiResponse[UserAuthResponse],
    status_code=status.HTTP_201_CREATED,
    summary="Register dashboard user",
)
@limiter.limit(settings.auth_rate_limit)
async def register_user(
    request: Request,
    payload: UserRegisterRequest,
    session: AsyncSession = Depends(get_db_session),
) -> dict:
    result = await auth_service.register_user(session, payload)
    return api_response("ok", "User registered successfully", result.model_dump())


@router.post(
    "/login",
    response_model=ApiResponse[UserAuthResponse],
    summary="Authenticate dashboard user",
)
@limiter.limit(settings.auth_rate_limit)
async def login_user(
    request: Request,
    payload: UserLoginRequest,
    session: AsyncSession = Depends(get_db_session),
) -> dict:
    result = await auth_service.login_user(session, payload)
    return api_response("ok", "Login successful", result.model_dump())


@router.post(
    "/refresh",
    response_model=ApiResponse[TokenBundleResponse],
    summary="Rotate dashboard tokens",
)
async def refresh_user_session(
    payload: RefreshTokenRequest,
    session: AsyncSession = Depends(get_db_session),
) -> dict:
    result = await auth_service.refresh_user_tokens(session, payload.refresh_token)
    return api_response("ok", "Tokens refreshed", result.model_dump())


@router.post(
    "/logout",
    response_model=ApiResponse[dict[str, str]],
    summary="Invalidate dashboard refresh token",
)
async def logout_user(
    payload: RefreshTokenRequest,
    session: AsyncSession = Depends(get_db_session),
) -> dict:
    await auth_service.logout_user(session, payload.refresh_token)
    return api_response("ok", "Session terminated", {"result": "logged_out"})


@router.get(
    "/me",
    response_model=ApiResponse[UserRead],
    summary="Get current dashboard user",
)
async def get_me(current_user=Depends(get_current_user)) -> dict:
    user = UserRead.model_validate(current_user)
    return api_response("ok", "Current user loaded", user.model_dump())


@router.patch(
    "/me/theme",
    response_model=ApiResponse[UserRead],
    summary="Update current user's dashboard theme",
)
async def update_my_theme(
    payload: ThemeUpdateRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    user = await auth_service.update_theme(session, current_user, payload.theme)
    return api_response("ok", "Theme updated", user.model_dump())


@router.get(
    "/sessions",
    response_model=ApiResponse[list[UserSessionRead]],
    summary="List current user sessions",
)
async def list_my_sessions(
    session: AsyncSession = Depends(get_db_session),
    auth_context: AuthContext = Depends(get_auth_context),
) -> dict:
    result = await auth_service.list_user_sessions(session, auth_context.user, auth_context.session_uuid)
    return api_response("ok", "User sessions loaded", [item.model_dump() for item in result])


@router.delete(
    "/sessions/{session_uuid}",
    response_model=ApiResponse[dict[str, str]],
    summary="Revoke one of the current user sessions",
)
async def revoke_my_session(
    session_uuid: UUID,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    await auth_service.revoke_user_session(session, current_user, session_uuid)
    return api_response("ok", "User session revoked", {"result": "revoked"})


@router.post(
    "/sessions/revoke-others",
    response_model=ApiResponse[dict[str, int]],
    summary="Revoke all other sessions of the current user",
)
async def revoke_other_sessions(
    payload: CurrentSessionRequest,
    session: AsyncSession = Depends(get_db_session),
    current_user=Depends(get_current_user),
) -> dict:
    revoked_count = await auth_service.revoke_other_user_sessions(session, current_user, payload.session_uuid)
    return api_response("ok", "Other user sessions revoked", {"revoked_count": revoked_count})
