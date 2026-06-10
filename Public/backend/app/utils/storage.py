from __future__ import annotations

import logging
import os
from pathlib import Path

logger = logging.getLogger(__name__)


def ensure_directory(directory: str) -> None:
    """Create ``directory`` (and parents), repairing broken path components.

    ``os.makedirs(..., exist_ok=True)`` is enough for a normal filesystem, but some
    container/volume setups (seen on Coolify deploys) leave a dangling symlink or a
    stray file partway down the path. That makes ``makedirs`` raise
    ``FileNotFoundError``/``NotADirectoryError`` even with ``exist_ok=True``. In that
    case we walk the path and replace any broken component with a real directory.
    """
    try:
        os.makedirs(directory, exist_ok=True)
        return
    except (FileNotFoundError, NotADirectoryError) as exc:
        logger.warning("makedirs failed for %s (%s); rebuilding path", directory, exc)

    path = Path(directory)
    parts = path.parts
    if not parts:
        return

    accum = Path(parts[0])
    for part in parts[1:]:
        accum = accum / part
        if accum.is_symlink() and not accum.exists():
            logger.warning("Replacing broken symlink in storage path: %s", accum)
            accum.unlink()
        elif accum.exists() and not accum.is_dir():
            logger.warning("Replacing non-directory in storage path: %s", accum)
            accum.unlink()
        if not accum.exists():
            accum.mkdir()
