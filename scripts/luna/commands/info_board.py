"""Implementation of ``luna.py info BOARD_ID``."""

from __future__ import annotations

import shutil
import textwrap

from ..boards import BoardDatabase, BoardRecord, CoreRecord, ProcessorRecord
from ..terminal import Terminal


BOARD_COLUMN = 17
DETAIL_INDENT = " " * (BOARD_COLUMN + 1)
CPU_INDENT = DETAIL_INDENT + "    "
CORE_INDENT = CPU_INDENT + "    "
COMMAND_INDENT = CORE_INDENT + "    "


def run(
    board_identifier: str,
    board_database: BoardDatabase,
    terminal: Terminal,
) -> int:
    board = board_database.get(board_identifier)
    if board is None:
        print(f"Unknown Luna board: {board_identifier}")
        candidates = _similar_identifiers(board_identifier, board_database)
        if candidates:
            print("Available matching boards: " + ", ".join(candidates))
        else:
            print("Use 'luna.py list' to show all available boards.")
        return 2

    _print_board(board, terminal)
    return 0


def _print_board(board: BoardRecord, terminal: Terminal) -> None:
    width = max(72, shutil.get_terminal_size(fallback=(120, 24)).columns)
    description = board.description or board.summary or "No description available."
    description = " ".join(description.split())
    description_width = max(40, width - BOARD_COLUMN - 1)
    lines = textwrap.wrap(
        description,
        width=description_width,
        break_long_words=False,
        break_on_hyphens=False,
    ) or [""]

    board_cell = f"{board.identifier:<{BOARD_COLUMN}}"
    print(f"{terminal.red(board_cell)} {lines[0]}")
    for line in lines[1:]:
        print(f"{DETAIL_INDENT}{line}")

    metadata = "  ".join(
        (
            f"{terminal.yellow('Firma:')} {board.company or '-'}",
            f"{terminal.yellow('Autor:')} {board.author or '-'}",
            f"{terminal.yellow('Lizenz:')} {board.license or '-'}",
        )
    )
    print(f"{DETAIL_INDENT}{metadata}")

    processors = [
        processor for processor in board.processors if processor.managed_cores
    ]
    if not processors:
        print(f"{CPU_INDENT}{terminal.cyan('CPU:')} -")
        print(
            f"{CORE_INDENT}{terminal.yellow('Kerne:')} "
            "keine von Luna verwalteten Kerne"
        )
        return

    for index, processor in enumerate(processors):
        if index:
            print()
        _print_processor(board, processor, terminal, width)

    if board.warnings:
        print()
        print(f"{DETAIL_INDENT}{terminal.yellow('Hinweise:')}")
        for warning in board.warnings:
            print(f"{CPU_INDENT}- {warning}")


def _print_processor(
    board: BoardRecord,
    processor: ProcessorRecord,
    terminal: Terminal,
    width: int,
) -> None:
    processor_id = terminal.bright_magenta(processor.identifier or "-")
    print(
        f"{CPU_INDENT}{terminal.cyan('CPU:')} {processor.display_name or '-'}  "
        f"{terminal.yellow('CPU-ID:')} {processor_id}  "
        f"{terminal.yellow('Zephyr-SoC:')} "
        f"{terminal.bright_magenta(processor.zephyr_soc or '-')}"
    )

    processor_details = _join_nonempty(
        processor.description,
        f"Rolle: {processor.role}" if processor.role else "",
        (
            f"Sysbuild-Core-ID: {processor.zephyr_primary_core}"
            if processor.zephyr_primary_core
            else ""
        ),
    )
    if processor_details:
        _print_wrapped(processor_details, CPU_INDENT + "    ", width, terminal.gray)

    if processor.module_identifier or processor.module_model:
        module = processor.module_model or processor.module_identifier or "-"
        module_id = processor.module_identifier or "-"
        print(
            f"{CPU_INDENT}    {terminal.yellow('Modul:')} {module}  "
            f"{terminal.yellow('Modul-ID:')} "
            f"{terminal.bright_magenta(module_id)}"
        )

    for core in processor.managed_cores:
        _print_core(board, processor, core, terminal, width)


def _print_core(
    board: BoardRecord,
    processor: ProcessorRecord,
    core: CoreRecord,
    terminal: Terminal,
    width: int,
) -> None:
    core_id = terminal.bright_magenta(core.identifier or "-")
    core_line = (
        f"{CORE_INDENT}{terminal.yellow('Kern:')} {core.display_name}  "
        f"{terminal.yellow('Core-ID:')} {core_id}"
    )
    if core.zephyr_cluster:
        core_line += (
            f"  {terminal.yellow('Zephyr-Cluster:')} "
            f"{terminal.bright_magenta(core.zephyr_cluster)}"
        )
    if core.description:
        core_line += f"  {terminal.gray(core.description)}"
    print(core_line)

    zephyr_target = _zephyr_target(board, processor, core)
    print(
        f"{COMMAND_INDENT}{terminal.gray('Zephyr-Target: ' + zephyr_target)}"
    )

    build_command = (
        f"./luna.py build {board.identifier} "
        f"{processor.identifier} {core.identifier}"
    )
    _print_wrapped(build_command, COMMAND_INDENT, width, terminal.bright_green)


def _zephyr_target(
    board: BoardRecord,
    processor: ProcessorRecord,
    core: CoreRecord,
) -> str:
    parts = [board.identifier, processor.zephyr_soc or "<zephyr-soc fehlt>"]
    if core.zephyr_cluster:
        parts.append(core.zephyr_cluster)
    elif len(processor.managed_cores) > 1:
        parts.append("<zephyr-cluster fehlt>")
    return "/".join(parts)


def _print_wrapped(text: str, indent: str, width: int, style) -> None:
    available = max(30, width - len(indent))
    for line in textwrap.wrap(
        " ".join(text.split()),
        width=available,
        break_long_words=False,
        break_on_hyphens=False,
    ) or [""]:
        print(f"{indent}{style(line)}")


def _join_nonempty(*values: str) -> str:
    return " · ".join(value.strip() for value in values if value.strip())


def _similar_identifiers(
    requested: str,
    board_database: BoardDatabase,
) -> list[str]:
    requested_folded = requested.casefold()
    matches = [
        identifier
        for identifier in board_database
        if requested_folded in identifier.casefold()
        or identifier.casefold() in requested_folded
    ]
    return sorted(matches, key=str.casefold)[:5]
