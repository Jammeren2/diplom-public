from __future__ import annotations

from typing import Any


class ApiException(Exception):
    def __init__(
        self,
        *,
        status_code: int,
        message: str,
        api_status: str = "error",
        data: Any | None = None,
    ) -> None:
        super().__init__(message)
        self.status_code = status_code
        self.message = message
        self.api_status = api_status
        self.data = data if data is not None else {}
