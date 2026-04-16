from __future__ import annotations

import hmac
import secrets
from datetime import datetime, timedelta, timezone
from hashlib import pbkdf2_hmac
from hashlib import sha256
from typing import Any

from jose import JWTError, jwt

from app.config import settings
from app.core.exceptions import ApiException

try:
    from passlib.context import CryptContext
except ImportError: 
    CryptContext = None

LEGACY_BCRYPT_CONTEXT = CryptContext(schemes=["bcrypt"], deprecated="auto") if CryptContext is not None else None
PASSWORD_SCHEME = "pbkdf2_sha256"
PASSWORD_ITERATIONS = 390_000
PASSWORD_SALT_BYTES = 16


def utcnow() -> datetime:
    return datetime.now(timezone.utc)


def get_password_hash(password: str) -> str:
    salt = secrets.token_bytes(PASSWORD_SALT_BYTES)
    derived_key = pbkdf2_hmac(
        "sha256",
        password.encode("utf-8"),
        salt,
        PASSWORD_ITERATIONS,
    )
    return f"{PASSWORD_SCHEME}${PASSWORD_ITERATIONS}${salt.hex()}${derived_key.hex()}"


def verify_password(plain_password: str, password_hash: str) -> bool:
    if password_hash.startswith(f"{PASSWORD_SCHEME}$"):
        return _verify_pbkdf2_password(plain_password, password_hash)

    if LEGACY_BCRYPT_CONTEXT is None:
        return False

    return LEGACY_BCRYPT_CONTEXT.verify(plain_password, password_hash)


def _verify_pbkdf2_password(plain_password: str, password_hash: str) -> bool:
    try:
        _, iterations_raw, salt_hex, expected_hash_hex = password_hash.split("$", 3)
        iterations = int(iterations_raw)
        salt = bytes.fromhex(salt_hex)
        expected_hash = bytes.fromhex(expected_hash_hex)
    except (TypeError, ValueError):
        return False

    candidate_hash = pbkdf2_hmac(
        "sha256",
        plain_password.encode("utf-8"),
        salt,
        iterations,
    )
    return hmac.compare_digest(candidate_hash, expected_hash)


def generate_refresh_token() -> str:
    return secrets.token_urlsafe(48)


def hash_token(token: str) -> str:
    return sha256(token.encode("utf-8")).hexdigest()


def create_access_token(*, subject: str, scope: str, expires_minutes: int, extra_claims: dict[str, Any] | None = None) -> str:
    issued_at = utcnow()
    expires_at = issued_at + timedelta(minutes=expires_minutes)
    payload: dict[str, Any] = {
        "sub": subject,
        "scope": scope,
        "type": "access",
        "iat": int(issued_at.timestamp()),
        "exp": int(expires_at.timestamp()),
    }
    if extra_claims:
        payload.update(extra_claims)
    return jwt.encode(payload, settings.secret_key, algorithm=settings.jwt_algorithm)


def decode_access_token(token: str) -> dict[str, Any]:
    try:
        payload = jwt.decode(token, settings.secret_key, algorithms=[settings.jwt_algorithm])
    except JWTError as exc:
        raise ApiException(status_code=401, message="Invalid or expired access token") from exc

    if payload.get("type") != "access":
        raise ApiException(status_code=401, message="Unsupported token type")
    return payload
