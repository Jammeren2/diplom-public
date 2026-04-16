from __future__ import annotations

from uuid import uuid4

from httpx import AsyncClient

from tests.helpers import assert_ok_response, build_auth_headers


async def test_user_auth_flow(client: AsyncClient) -> None:
    username = f"auth_user_{uuid4().hex[:8]}"
    password = "StrongPass123!"

    register_response = await client.post(
        "/api/v1/auth/register",
        json={"username": username, "password": password},
    )
    register_payload = assert_ok_response(register_response, expected_status_code=201)
    register_data = register_payload["data"]

    assert register_data["user"]["username"] == username
    assert register_data["access_token"]
    assert register_data["refresh_token"]

    me_response = await client.get(
        "/api/v1/auth/me",
        headers=build_auth_headers(register_data["access_token"]),
    )
    me_payload = assert_ok_response(me_response)
    assert me_payload["data"]["username"] == username

    login_response = await client.post(
        "/api/v1/auth/login",
        json={"username": username, "password": password},
    )
    login_payload = assert_ok_response(login_response)
    login_data = login_payload["data"]
    assert login_data["user"]["uuid"] == register_data["user"]["uuid"]

    sessions_response = await client.get(
        "/api/v1/auth/sessions",
        headers=build_auth_headers(login_data["access_token"]),
    )
    sessions_payload = assert_ok_response(sessions_response)
    session_ids = [item["uuid"] for item in sessions_payload["data"]]
    assert register_data["session_uuid"] in session_ids
    assert login_data["session_uuid"] in session_ids
    current_sessions = [item for item in sessions_payload["data"] if item["is_current"]]
    assert len(current_sessions) == 1
    assert current_sessions[0]["uuid"] == login_data["session_uuid"]

    revoke_session_response = await client.delete(
        f"/api/v1/auth/sessions/{register_data['session_uuid']}",
        headers=build_auth_headers(login_data["access_token"]),
    )
    revoke_session_payload = assert_ok_response(revoke_session_response)
    assert revoke_session_payload["data"]["result"] == "revoked"

    refresh_response = await client.post(
        "/api/v1/auth/refresh",
        json={"refresh_token": login_data["refresh_token"]},
    )
    refresh_payload = assert_ok_response(refresh_response)
    refresh_data = refresh_payload["data"]
    assert refresh_data["access_token"]
    assert refresh_data["refresh_token"] != login_data["refresh_token"]
    assert refresh_data["session_uuid"] != login_data["session_uuid"]

    second_login_response = await client.post(
        "/api/v1/auth/login",
        json={"username": username, "password": password},
    )
    second_login_payload = assert_ok_response(second_login_response)
    second_login_data = second_login_payload["data"]

    revoke_others_response = await client.post(
        "/api/v1/auth/sessions/revoke-others",
        headers=build_auth_headers(refresh_data["access_token"]),
        json={"session_uuid": refresh_data["session_uuid"]},
    )
    revoke_others_payload = assert_ok_response(revoke_others_response)
    assert revoke_others_payload["data"]["revoked_count"] == 1

    sessions_after_revoke_response = await client.get(
        "/api/v1/auth/sessions",
        headers=build_auth_headers(refresh_data["access_token"]),
    )
    sessions_after_revoke_payload = assert_ok_response(sessions_after_revoke_response)
    remaining_session_ids = [item["uuid"] for item in sessions_after_revoke_payload["data"]]
    assert remaining_session_ids == [refresh_data["session_uuid"]]
    assert second_login_data["session_uuid"] not in remaining_session_ids
    assert sessions_after_revoke_payload["data"][0]["is_current"] is True

    logout_response = await client.post(
        "/api/v1/auth/logout",
        json={"refresh_token": refresh_data["refresh_token"]},
    )
    logout_payload = assert_ok_response(logout_response)
    assert logout_payload["data"]["result"] == "logged_out"
