"""Detect stale CMake state before West can use its cached paths."""

from __future__ import annotations

import os
import sys
from collections.abc import Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path
from uuid import uuid4


@dataclass(frozen=True, slots=True)
class BuildDirectoryIssue:
    detail: str
    automatic: bool = False


@contextmanager
def workspace_build_lock(path: Path) -> Iterator[None]:
    """Keep Luna build, repair and flash operations from interleaving."""
    with path.open("a+b") as lock:
        try:
            if os.name == "nt":
                import msvcrt

                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl

                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise OSError(f"Could not lock {path} for build or flash: {error}") from error
        yield


def inspect(
    directory: Path,
    source: Path,
    board: str,
    sysbuild: bool,
    *,
    reuse_only: bool = False,
) -> BuildDirectoryIssue | None:
    """Compare the cached paths with the actual directory and requested target."""
    if directory.is_symlink():
        return BuildDirectoryIssue(f"The build path is a symbolic link to {directory.readlink()}.")
    if not directory.exists():
        if reuse_only:
            return BuildDirectoryIssue("The recorded build directory is missing.", automatic=True)
        return None
    if not directory.is_dir():
        return BuildDirectoryIssue("The build path is not a directory.")

    cache = directory / "CMakeCache.txt"
    if cache.is_symlink():
        return BuildDirectoryIssue(f"{cache} is a symbolic link.")
    if not cache.is_file():
        if any(directory.iterdir()):
            return BuildDirectoryIssue(f"The directory contains files but has no regular {cache.name}.")
        if reuse_only:
            return BuildDirectoryIssue("The recorded build directory is empty.", automatic=True)
        return None

    try:
        values = _read_cache(cache)
    except (OSError, UnicodeError) as error:
        return BuildDirectoryIssue(f"Could not read {cache}: {error}")

    cached_source = values.get("APP_DIR") or values.get("APPLICATION_SOURCE_DIR")
    required = {
        "CMAKE_CACHEFILE_DIR": values.get("CMAKE_CACHEFILE_DIR"),
        "APPLICATION_BINARY_DIR": values.get("APPLICATION_BINARY_DIR"),
        "CMAKE_HOME_DIRECTORY": values.get("CMAKE_HOME_DIRECTORY"),
        "APP_DIR or APPLICATION_SOURCE_DIR": cached_source,
        "ZEPHYR_BASE": values.get("ZEPHYR_BASE"),
    }
    invalid = [key for key, value in required.items() if not value or not Path(value).is_absolute()]
    cached_board = values.get("CACHED_BOARD") or values.get("BOARD")
    if not cached_board:
        invalid.append("CACHED_BOARD or BOARD")
    if invalid:
        return BuildDirectoryIssue(f"{cache.name} has missing or invalid values: {', '.join(invalid)}.")

    cached_directory = Path(values["CMAKE_CACHEFILE_DIR"])
    binary_directory = Path(values["APPLICATION_BINARY_DIR"])
    zephyr = Path(values["ZEPHYR_BASE"])
    home = Path(values["CMAKE_HOME_DIRECTORY"])
    application = Path(cached_source)
    sysbuild_home = zephyr / "share" / "sysbuild"
    cached_sysbuild = home == sysbuild_home or values.get("CMAKE_PROJECT_NAME") == "sysbuild_toplevel"

    problems = []
    if cached_directory.resolve() != directory.resolve():
        problems.append(f"CMake recorded {cached_directory} as the build directory. The current directory is {directory}.")
    if binary_directory.resolve() != directory.resolve():
        problems.append(f"West's pristine operation points to {binary_directory} instead of {directory}.")
    if not (zephyr / "cmake" / "pristine.cmake").is_file():
        problems.append(f"The cached Zephyr directory cannot provide pristine.cmake: {zephyr}.")
    expected_home = sysbuild_home if cached_sysbuild else application
    if home.resolve() != expected_home.resolve() or not (home / "CMakeLists.txt").is_file():
        problems.append(f"CMake source {home} is unavailable or inconsistent with the cached application {application}.")
    if cached_sysbuild != sysbuild:
        problems.append(f"The cache uses Sysbuild={cached_sysbuild}. The requested target uses Sysbuild={sysbuild}.")

    # A saved flash selection may point at a directory later rebuilt by West
    # for another application. Compare before using any recorded flash files.
    matching_source = application.resolve() == source.resolve()
    if not matching_source and application.is_relative_to(cached_directory.parent):
        moved_source = directory.parent / application.relative_to(cached_directory.parent)
        matching_source = moved_source.resolve() == source.resolve()
    ambiguous_target = reuse_only and (cached_board != board or not matching_source or cached_sysbuild != sysbuild)
    if ambiguous_target:
        problems.append(
            f"Cached target: {cached_board}, {application}. Saved target: {board}, {source}."
        )

    if problems:
        return BuildDirectoryIssue("\n".join(problems), automatic=not ambiguous_target)
    return None


def repair(directory: Path, issue: BuildDirectoryIssue) -> bool:
    """Move the old directory aside so CMake starts with a clean build path."""
    print(f"[Luna:warning] Build directory {directory}\n{issue.detail}", file=sys.stderr)
    if not issue.automatic and not _confirm_rebuild(directory):
        return False
    if directory.exists() or directory.is_symlink():
        backup = directory.with_name(f"{directory.name}.luna-backup-{uuid4().hex[:12]}")
        directory.rename(backup)
        print(f" + preserved previous build at {backup}", flush=True)
    print(f" + rebuilding in {directory}", flush=True)
    return True


def _confirm_rebuild(directory: Path) -> bool:
    print(
        f"[Luna] Rebuilding in {directory} will move any existing entry there to a backup.",
        file=sys.stderr,
    )
    if sys.stdin is None or not sys.stdin.isatty():
        print("[Luna:error] Run this command in an interactive terminal to confirm the rebuild.", file=sys.stderr)
        return False
    try:
        answer = input("Rebuild this firmware now? [y/N] ").strip().casefold()
    except (EOFError, KeyboardInterrupt):
        answer = ""
    if answer not in {"y", "yes", "j", "ja"}:
        print("[Luna] Rebuild cancelled.", file=sys.stderr)
        return False
    return True


def _read_cache(path: Path) -> dict[str, str]:
    values = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if not line or line.startswith(("#", "//")):
            continue
        entry, separator, value = line.partition("=")
        key, kind_separator, _ = entry.partition(":")
        if separator and kind_separator:
            values[key] = value
    return values
