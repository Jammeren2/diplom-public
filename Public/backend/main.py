from __future__ import annotations

import logging
import os

from fastapi import FastAPI
from fastapi.encoders import jsonable_encoder
from fastapi.exceptions import RequestValidationError
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import JSONResponse
from slowapi.errors import RateLimitExceeded
from starlette.exceptions import HTTPException as StarletteHTTPException

from app.api.v1.api import api_router
from app.config import settings
from app.core.exceptions import ApiException
from app.core.ratelimit import limiter, rate_limit_exceeded_handler
from app.database import check_database_connection
from app.schemas.common import ApiResponse, HealthPayload
from app.utils.responses import api_response
from app.utils.storage import ensure_directory

logger = logging.getLogger(__name__)


def create_application() -> FastAPI:
    app = FastAPI(
        title=settings.app_name,
        version=settings.app_version,
        docs_url="/docs",
        redoc_url="/redoc",
        openapi_url="/openapi.json",
    )

    app.state.limiter = limiter
    app.add_exception_handler(RateLimitExceeded, rate_limit_exceeded_handler)

    app.add_middleware(
        CORSMiddleware,
        allow_origins=["*"],
        allow_credentials=True,
        allow_methods=["*"],
        allow_headers=["*"],
    )

    app.include_router(api_router, prefix=settings.api_v1_prefix)

    @app.on_event("startup")
    async def _prepare_storage() -> None:
        # Make sure the upload directories exist up front so the first plan/photo
        # upload doesn't 500 on a fresh container.
        for directory in (settings.photo_storage_dir, os.path.join(settings.photo_storage_dir, "plans")):
            try:
                ensure_directory(directory)
            except Exception as exc:  # noqa: BLE001 - never block startup on storage prep
                logger.warning("Could not prepare storage directory %s: %s", directory, exc)

    @app.exception_handler(ApiException)
    async def api_exception_handler(_, exc: ApiException) -> JSONResponse:
        return JSONResponse(
            status_code=exc.status_code,
            content=jsonable_encoder(api_response(exc.api_status, exc.message, exc.data)),
        )

    @app.exception_handler(StarletteHTTPException)
    async def http_exception_handler(_, exc: StarletteHTTPException) -> JSONResponse:
        message = exc.detail if isinstance(exc.detail, str) else "HTTP error"
        return JSONResponse(
            status_code=exc.status_code,
            content=jsonable_encoder(api_response("error", message)),
        )

    @app.exception_handler(RequestValidationError)
    async def validation_exception_handler(_, exc: RequestValidationError) -> JSONResponse:
        return JSONResponse(
            status_code=422,
            content=jsonable_encoder(
                api_response(
                    "error",
                    "Request validation failed",
                    {"errors": exc.errors()},
                )
            ),
        )

    @app.exception_handler(Exception)
    async def unhandled_exception_handler(_, exc: Exception) -> JSONResponse:
        logger.exception("Unhandled application error", exc_info=exc)
        return JSONResponse(
            status_code=500,
            content=jsonable_encoder(api_response("error", "Internal Server Error")),
        )

    @app.get("/", response_model=ApiResponse[HealthPayload], tags=["system"], summary="API root")
    async def root() -> dict:
        payload = HealthPayload(service=settings.app_name, version=settings.app_version)
        return api_response("ok", "API is ready", payload.model_dump())

    @app.get("/health", response_model=ApiResponse[HealthPayload], tags=["system"], summary="Application health")
    async def health() -> dict:
        await check_database_connection()
        payload = HealthPayload(service=settings.app_name, version=settings.app_version)
        return api_response("ok", "Database connection is healthy", payload.model_dump())

    return app


app = create_application()
