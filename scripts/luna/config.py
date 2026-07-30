"""Loading and updating the persistent LunaRTOS TOML configuration."""

from __future__ import annotations

import contextlib
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Any

try:
    import tomllib
except ModuleNotFoundError:  # Python 3.10
    import tomli as tomllib


CONFIG_SCHEMA = 1


class ConfigError(RuntimeError):
    """Raised when the Luna configuration cannot be read or updated."""


@dataclass(frozen=True, slots=True)
class BuildSelection:
    """Last successfully built target, used by later commands such as flash."""

    board: str
    processor: str
    target: str
    zephyr_board: str
    source_directory: str
    build_directory: str
    sysbuild: bool


def load_config(path: Path) -> dict[str, Any]:
    """Load and minimally validate ``config.toml``."""
    try:
        with path.open("rb") as source:
            config = tomllib.load(source)
    except FileNotFoundError as error:
        raise ConfigError(f"Luna configuration does not exist: {path}") from error
    except (OSError, tomllib.TOMLDecodeError) as error:
        raise ConfigError(f"Could not read Luna configuration {path}: {error}") from error

    schema = config.get("schema_version")
    if schema != CONFIG_SCHEMA:
        raise ConfigError(
            f"Unsupported Luna configuration schema {schema!r}; "
            f"expected {CONFIG_SCHEMA}."
        )
    return config


def save_last_build(path: Path, selection: BuildSelection) -> None:
    """Atomically replace the ``[build.last]`` table while preserving the rest."""
    try:
        original = path.read_text(encoding="utf-8")
    except FileNotFoundError as error:
        raise ConfigError(f"Luna configuration does not exist: {path}") from error
    except OSError as error:
        raise ConfigError(f"Could not read Luna configuration {path}: {error}") from error

    # Refuse to modify malformed or incompatible configuration files.
    load_config(path)

    lines = original.splitlines()
    retained: list[str] = []
    inside_last_build = False

    for line in lines:
        stripped = line.strip()
        if stripped == "[build.last]":
            inside_last_build = True
            continue
        if inside_last_build and stripped.startswith("[") and stripped.endswith("]"):
            inside_last_build = False
        if not inside_last_build:
            retained.append(line)

    while retained and not retained[-1].strip():
        retained.pop()

    retained.extend(
        [
            "",
            "[build.last]",
            f"board = {_toml_string(selection.board)}",
            f"processor = {_toml_string(selection.processor)}",
            f"target = {_toml_string(selection.target)}",
            f"zephyr_board = {_toml_string(selection.zephyr_board)}",
            f"source_directory = {_toml_string(selection.source_directory)}",
            f"build_directory = {_toml_string(selection.build_directory)}",
            f"sysbuild = {'true' if selection.sysbuild else 'false'}",
            "",
        ]
    )

    _atomic_write(path, "\n".join(retained))


def _toml_string(value: str) -> str:
    escaped = (
        value.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\b", "\\b")
        .replace("\t", "\\t")
        .replace("\n", "\\n")
        .replace("\f", "\\f")
        .replace("\r", "\\r")
    )
    return f'"{escaped}"'


def _atomic_write(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{os.getpid()}.tmp")
    try:
        with temporary.open("x", encoding="utf-8", newline="\n") as output:
            output.write(content)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, path)
    except OSError as error:
        raise ConfigError(f"Could not update Luna configuration {path}: {error}") from error
    finally:
        with contextlib.suppress(OSError):
            temporary.unlink()
