from __future__ import annotations

import os
from dataclasses import dataclass

DEFAULT_DATABASE_URL = (
    "postgresql+asyncpg://postgres:"
    "CHANGE_ME"
    "@127.0.0.1:5876/postgres"
)


def _as_bool(value: str | None, *, default: bool = False) -> bool:
    if value is None:
        return default
    return value.strip().lower() in {"1", "true", "yes", "on"}


def _as_int(value: str | None, *, default: int) -> int:
    if value is None:
        return default
    try:
        return int(value.strip())
    except ValueError:
        return default


@dataclass(frozen=True, slots=True)
class Settings:
    database_url: str = os.getenv("DATABASE_URL", DEFAULT_DATABASE_URL)
    sql_echo: bool = _as_bool(os.getenv("SQL_ECHO"))
    app_name: str = os.getenv("APP_NAME", "Diplom Backend API")
    app_version: str = os.getenv("APP_VERSION", "0.1.0")
    api_v1_prefix: str = os.getenv("API_V1_PREFIX", "/api/v1")
    secret_key: str = os.getenv("SECRET_KEY", "change-me-before-production")
    jwt_algorithm: str = os.getenv("JWT_ALGORITHM", "HS256")
    access_token_expire_minutes: int = _as_int(
        os.getenv("ACCESS_TOKEN_EXPIRE_MINUTES"),
        default=30,
    )
    refresh_token_expire_days: int = _as_int(
        os.getenv("REFRESH_TOKEN_EXPIRE_DAYS"),
        default=30,
    )
    device_access_token_expire_minutes: int = _as_int(
        os.getenv("DEVICE_ACCESS_TOKEN_EXPIRE_MINUTES"),
        default=30,
    )
    photo_storage_dir: str = os.getenv(
        "PHOTO_STORAGE_DIR",
        os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "storage", "photos"),
    )
    max_photo_bytes: int = _as_int(os.getenv("MAX_PHOTO_BYTES"), default=8 * 1024 * 1024)
    rate_limit_enabled: bool = _as_bool(os.getenv("RATE_LIMIT_ENABLED"), default=True)
    # Rate limit applied to the sensitive auth/device endpoints (slowapi syntax).
    auth_rate_limit: str = os.getenv("AUTH_RATE_LIMIT", "20/minute")


settings = Settings()
