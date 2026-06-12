from __future__ import annotations

from fastapi import Request
from fastapi.encoders import jsonable_encoder
from fastapi.responses import JSONResponse
from slowapi import Limiter
from slowapi.errors import RateLimitExceeded
from slowapi.util import get_remote_address

from app.config import settings
from app.utils.responses import api_response

# Shared limiter instance. Keyed by client IP and disabled in tests via the
# RATE_LIMIT_ENABLED setting so the suite is not throttled.
limiter = Limiter(key_func=get_remote_address, enabled=settings.rate_limit_enabled)


async def rate_limit_exceeded_handler(_: Request, exc: RateLimitExceeded) -> JSONResponse:
    """Return throttling errors in the application's standard envelope."""
    return JSONResponse(
        status_code=429,
        content=jsonable_encoder(
            api_response("error", "Too many requests, please slow down")
        ),
    )
