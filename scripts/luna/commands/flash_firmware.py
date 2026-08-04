"""Implementation of ``luna.py flash [BOARD_ID PROCESSOR_ID TARGET]``."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path
from typing import Any

from ..boards import BoardDatabase
from ..config import BuildSelection, ConfigError, load_config, save_last_build
from ..context import RuntimeContext
from ..terminal import Terminal
from . import build_firmware


def run(
    board_identifier: str | None,
    processor_identifier: str | None,
    target_identifier: str | None,
    board_database: BoardDatabase,
    context: RuntimeContext,
    terminal: Terminal,
    *,
    dry_run: bool = False,
    verbosity: int = 0,
) -> int:
    """Build when required and flash a Luna firmware target.

    With no identifiers, the build directory stored by the last successful
    ``luna.py build`` (or explicit ``luna.py flash``) is used.

    When identifiers are supplied, all three are required. The requested target
    is first configured with ``west build -p auto``. This lets West reuse a
    matching build directory and make it pristine when board or application
    changed. Afterwards, ``west flash`` flashes that build directory.
    """
    verbosity = max(0, int(verbosity))
    identifiers = (board_identifier, processor_identifier, target_identifier)
    supplied = tuple(value is not None for value in identifiers)

    if any(supplied) and not all(supplied):
        print(
            "[Luna:error] Specify either no flash target or all three "
            "identifiers: BOARD_ID PROCESSOR_ID TARGET.",
            file=sys.stderr,
        )
        return 2

    build_command: list[str] | None = None
    selection: BuildSelection

    if all(supplied):
        assert board_identifier is not None
        assert processor_identifier is not None
        assert target_identifier is not None

        try:
            target = build_firmware.resolve_build_target(
                board_identifier,
                processor_identifier,
                target_identifier,
                board_database,
                context,
            )
            build_firmware.prepare_build_target(target)
            build_command = build_firmware.create_west_build_command(
                target,
                pristine="auto",
            )
            build_command = _add_west_verbosity(build_command, verbosity)
            selection = build_firmware.create_build_selection(target, context)
        except (OSError, ValueError) as error:
            print(f"[Luna:error] {error}", file=sys.stderr)
            return 2

        build_directory = target.build_directory
        print(" + flash target supplied explicitly")
    else:
        try:
            selection = _load_last_build(context.config_file)
        except ConfigError as error:
            print(f"[Luna:error] {error}", file=sys.stderr)
            return 2

        build_directory = _stored_path(
            selection.build_directory,
            context.repository,
        )
        print(" + using the last successful build selection")

    print(f" + board: {selection.board}")
    print(f" + processor: {selection.processor}")
    print(f" + target: {selection.target}")
    print(f" + Zephyr board: {selection.zephyr_board}")
    print(f" + build directory: {build_directory}")
    print(f" + Sysbuild: {'yes' if selection.sysbuild else 'no'}")

    if verbosity:
        print(f" + West verbosity level: {verbosity}")

    flash_command = create_west_flash_command(
        build_directory,
        verbosity=verbosity,
    )

    if dry_run:
        if build_command is not None:
            print(
                " + prepare command: "
                f"{terminal.bright_green(_format_command(build_command))}"
            )
        print(
            " + flash command: "
            f"{terminal.bright_green(_format_command(flash_command))}"
        )
        return 0

    if build_command is not None:
        result = _run_west(
            build_command,
            context,
            terminal,
            action="Firmware preparation",
            verbosity=verbosity,
        )
        if result != 0:
            return result

        try:
            save_last_build(context.config_file, selection)
        except ConfigError as error:
            # Flashing can still continue because the build itself succeeded.
            print(
                "[Luna:warning] The selected build was prepared, but its "
                f"selection could not be saved: {error}",
                file=sys.stderr,
            )

    if not build_directory.is_dir():
        print(
            f"[Luna:error] Build directory does not exist: {build_directory}\n"
            "Run 'luna.py build BOARD_ID PROCESSOR_ID TARGET' first, or pass "
            "the three target identifiers to 'luna.py flash'.",
            file=sys.stderr,
        )
        return 2

    result = _run_west(
        flash_command,
        context,
        terminal,
        action="Firmware flash",
        verbosity=verbosity,
    )
    if result != 0:
        return result

    print(" + firmware flashed successfully")
    return 0


def create_west_flash_command(
    build_directory: Path,
    *,
    verbosity: int = 0,
) -> list[str]:
    """Create a shell-free West invocation for one build directory."""
    command = [
        sys.executable,
        "-m",
        "west",
    ]
    if verbosity > 0:
        command.append("-" + ("v" * verbosity))
    command.extend(
        [
            "flash",
            "-d",
            str(build_directory),
        ]
    )
    return command


def _add_west_verbosity(
    command: list[str],
    verbosity: int,
) -> list[str]:
    """Insert West's global verbosity option before its subcommand."""
    if verbosity <= 0:
        return command

    if len(command) < 4 or command[1:3] != ["-m", "west"]:
        raise ValueError(
            "Cannot add West verbosity to an unexpected command layout."
        )

    return [
        *command[:3],
        "-" + ("v" * verbosity),
        *command[3:],
    ]


def _load_last_build(path: Path) -> BuildSelection:
    """Load the build selection written by ``save_last_build``.

    Both ``[build]`` and a possible future ``[build.last]`` representation are
    accepted. This keeps the flash command tolerant of the early Luna config
    layout while the schema is still version 1.
    """
    config = load_config(path)
    raw: Any = config.get("build")

    if not isinstance(raw, dict):
        raise ConfigError(
            "No previous build selection is stored. Run "
            "'luna.py build BOARD_ID PROCESSOR_ID TARGET' first."
        )

    nested = raw.get("last")
    if isinstance(nested, dict):
        raw = nested

    required = (
        "board",
        "processor",
        "target",
        "zephyr_board",
        "source_directory",
        "build_directory",
        "sysbuild",
    )
    missing = [name for name in required if name not in raw]
    if missing:
        raise ConfigError(
            "The stored build selection is incomplete "
            f"(missing: {', '.join(missing)}). Run a build again."
        )

    values: dict[str, Any] = {}
    for name in required[:-1]:
        value = raw.get(name)
        if not isinstance(value, str) or not value.strip():
            raise ConfigError(
                f"The stored build value {name!r} is invalid. Run a build again."
            )
        values[name] = value.strip()

    sysbuild = raw.get("sysbuild")
    if not isinstance(sysbuild, bool):
        raise ConfigError(
            "The stored build value 'sysbuild' is invalid. Run a build again."
        )

    return BuildSelection(
        board=values["board"],
        processor=values["processor"],
        target=values["target"],
        zephyr_board=values["zephyr_board"],
        source_directory=values["source_directory"],
        build_directory=values["build_directory"],
        sysbuild=sysbuild,
    )


def _stored_path(value: str, repository: Path) -> Path:
    path = Path(value).expanduser()
    if path.is_absolute():
        return path.resolve()
    return (repository / path).resolve()


def _run_west(
    command: list[str],
    context: RuntimeContext,
    terminal: Terminal,
    *,
    action: str,
    verbosity: int = 0,
) -> int:
    if verbosity > 0:
        print(
            f" + executing: "
            f"{terminal.bright_green(_format_command(command))}"
        )

    try:
        completed = subprocess.run(
            command,
            cwd=context.repository,
            check=False,
        )
    except OSError as error:
        print(
            f"[Luna:error] Could not start West for {action.lower()}: {error}",
            file=sys.stderr,
        )
        return 2

    if completed.returncode != 0:
        print(
            f"[Luna:error] {action} failed with exit code "
            f"{completed.returncode}.",
            file=sys.stderr,
        )
        return int(completed.returncode or 1)
    return 0


def _format_command(command: list[str]) -> str:
    return " ".join(_quote_argument(argument) for argument in command)


def _quote_argument(argument: str) -> str:
    if argument and all(
        character.isalnum() or character in "-._/:#=+"
        for character in argument
    ):
        return argument
    return '"' + argument.replace("\\", "\\\\").replace('"', '\\"') + '"'
