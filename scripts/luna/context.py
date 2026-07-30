"""Runtime context handed over by the Luna stage-0 bootstrapper."""

from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from typing import Mapping


class ContextError(RuntimeError):
    """Raised when the manager was started without a valid bootstrap context."""


@dataclass(frozen=True, slots=True)
class RuntimeContext:
    """Verified paths and flags supplied by the bootstrapper."""

    workspace: Path
    repository: Path
    bootstrap_file: Path
    venv: Path
    state_file: Path
    config_file: Path
    bootstrap_version: str
    bootstrap_api: int
    offline: bool

    @property
    def board_cache_file(self) -> Path:
        """Persistent cache used by the Luna board database."""
        return self.workspace / ".luna" / "boards-cache.json"

    @classmethod
    def from_environment(
        cls,
        environment: Mapping[str, str] | None = None,
    ) -> "RuntimeContext":
        env = os.environ if environment is None else environment

        if env.get("LUNA_BOOTSTRAPPED") != "1":
            raise ContextError(
                "The Luna manager must be started through the stage-0 luna.py "
                "bootstrapper."
            )

        def required(name: str) -> str:
            value = env.get(name, "").strip()
            if not value:
                raise ContextError(f"Missing bootstrap environment variable: {name}")
            return value

        try:
            bootstrap_api = int(required("LUNA_BOOTSTRAP_API"))
        except ValueError as error:
            raise ContextError("LUNA_BOOTSTRAP_API is not a valid integer.") from error

        return cls(
            workspace=Path(required("LUNA_WORKSPACE")).resolve(),
            repository=Path(required("LUNA_REPOSITORY")).resolve(),
            bootstrap_file=Path(required("LUNA_BOOTSTRAP_FILE")).resolve(),
            venv=Path(required("LUNA_VENV")).resolve(),
            state_file=Path(required("LUNA_STATE_FILE")).resolve(),
            config_file=Path(required("LUNA_CONFIG_FILE")).resolve(),
            bootstrap_version=required("LUNA_BOOTSTRAP_VERSION"),
            bootstrap_api=bootstrap_api,
            offline=env.get("LUNA_OFFLINE") == "1",
        )
