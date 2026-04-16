from __future__ import annotations

import zlib
from uuid import uuid4

from httpx import AsyncClient, Response


def build_auth_headers(access_token: str) -> dict[str, str]:
    return {"Authorization": f"Bearer {access_token}"}


def compute_crc32_hardware_hash(ssid: str, password_length: int) -> str:
    seed = f"{ssid}{password_length}".encode("utf-8")
    return str(zlib.crc32(seed) & 0xFFFFFFFF)


async def register_dashboard_user(
    client: AsyncClient,
    *,
    username_prefix: str,
    password: str = "StrongPass123!",
) -> dict:
    username = f"{username_prefix}_{uuid4().hex[:8]}"
    response = await client.post(
        "/api/v1/auth/register",
        json={"username": username, "password": password},
    )
    assert response.status_code == 201, response.text
    payload = response.json()
    assert payload["status"] == "ok"
    return payload["data"]


def assert_ok_response(response: Response, expected_status_code: int = 200) -> dict:
    assert response.status_code == expected_status_code, response.text
    payload = response.json()
    assert payload["status"] == "ok"
    return payload
