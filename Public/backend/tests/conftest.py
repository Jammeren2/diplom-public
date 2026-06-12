from __future__ import annotations

import os
import sys
from pathlib import Path
from uuid import uuid4

import pytest_asyncio
from httpx import ASGITransport, AsyncClient
from sqlalchemy import text
from sqlalchemy.ext.asyncio import AsyncSession, async_sessionmaker, create_async_engine

BACKEND_DIR = Path(__file__).resolve().parents[1]
if str(BACKEND_DIR) not in sys.path:
    sys.path.insert(0, str(BACKEND_DIR))

# Disable request throttling before the app/settings are imported so the test
# suite isn't rate limited by the auth/device endpoints.
os.environ.setdefault("RATE_LIMIT_ENABLED", "false")

from app.api.deps import get_db_session
from app.config import DEFAULT_DATABASE_URL
from app.database import Base
from app.models.device import DeviceType
import main

TEST_DATABASE_URL = (
    os.getenv("TEST_DATABASE_URL")
    or os.getenv("DATABASE_URL")
    or DEFAULT_DATABASE_URL
)


@pytest_asyncio.fixture
async def session_factory() -> async_sessionmaker[AsyncSession]:
    schema_name = f"test_api_{uuid4().hex}"
    admin_engine = create_async_engine(TEST_DATABASE_URL, pool_pre_ping=True)
    schema_engine = create_async_engine(
        TEST_DATABASE_URL,
        pool_pre_ping=True,
        connect_args={"server_settings": {"search_path": schema_name}},
    )

    async with admin_engine.begin() as connection:
        await connection.execute(text(f'CREATE SCHEMA IF NOT EXISTS "{schema_name}"'))

    async with schema_engine.begin() as connection:
        await connection.run_sync(Base.metadata.create_all)

    factory = async_sessionmaker(schema_engine, class_=AsyncSession, expire_on_commit=False)

    async with factory() as session:
        session.add_all(
            [
                DeviceType(name="ImpactDetector", description="Impact detector device"),
                DeviceType(name="AirQualityStation", description="Air quality station device"),
            ]
        )
        await session.commit()

    try:
        yield factory
    finally:
        await schema_engine.dispose()
        async with admin_engine.begin() as connection:
            await connection.execute(text(f'DROP SCHEMA IF EXISTS "{schema_name}" CASCADE'))
        await admin_engine.dispose()


@pytest_asyncio.fixture
async def client(session_factory: async_sessionmaker[AsyncSession]) -> AsyncClient:
    async def override_get_db_session() -> AsyncSession:
        async with session_factory() as session:
            yield session

    main.app.dependency_overrides[get_db_session] = override_get_db_session

    transport = ASGITransport(app=main.app)
    async with AsyncClient(transport=transport, base_url="http://testserver") as http_client:
        yield http_client

    main.app.dependency_overrides.clear()
