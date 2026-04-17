from __future__ import annotations

from typing import Any


def api_response(status: str, message: str, data: Any | None = None) -> dict[str, Any]:
    return {
        "status": status,
        "message": message,
        "data": {} if data is None else data,
    }
