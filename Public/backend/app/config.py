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


@dataclass(frozen=True, slots=True)
class Settings:
    database_url: str = os.getenv("DATABASE_URL", DEFAULT_DATABASE_URL)
    sql_echo: bool = _as_bool(os.getenv("SQL_ECHO"))


settings = Settings()

