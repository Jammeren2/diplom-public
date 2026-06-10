from __future__ import annotations

from fastapi import APIRouter

from app.api.v1.endpoints import auth, control, devices, telemetry, topology, ws

api_router = APIRouter()
api_router.include_router(auth.router, prefix="/auth", tags=["auth"])
api_router.include_router(devices.router, prefix="/devices", tags=["devices"])
api_router.include_router(telemetry.router, prefix="/devices", tags=["telemetry"])
api_router.include_router(control.router, prefix="/devices", tags=["control"])
api_router.include_router(topology.router, prefix="/objects", tags=["topology"])
api_router.include_router(ws.router, tags=["websocket"])
