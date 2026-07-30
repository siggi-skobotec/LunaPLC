"""Implementation of ``luna.py list``."""

from __future__ import annotations

import shutil
import textwrap

from ..boards import BoardDatabase, BoardRecord
from ..terminal import Terminal


BOARD_COLUMN = 17
CPU_COLUMN = 24


def run(board_database: BoardDatabase, terminal: Terminal) -> int:
    boards = sorted(board_database.values(), key=lambda board: board.identifier.casefold())
    if not boards:
        print("No usable Luna boards found.")
        return 0

    width = shutil.get_terminal_size(fallback=(120, 24)).columns
    description_width = max(32, width - BOARD_COLUMN - 1)

    for index, board in enumerate(boards):
        if index:
            print()
        _print_board(board, terminal, description_width)

    return 0


def _print_board(
    board: BoardRecord,
    terminal: Terminal,
    description_width: int,
) -> None:
    description = board.description or board.summary or "No description available."
    description = textwrap.shorten(
        " ".join(description.split()),
        width=description_width,
        placeholder="...",
    )

    board_cell = f"{board.identifier:<{BOARD_COLUMN}}"
    print(f"{terminal.red(board_cell)} {description}")

    indent = " " * (BOARD_COLUMN + 1)
    metadata = "  ".join(
        (
            f"{terminal.yellow('Firma:')} {board.company or '-'}",
            f"{terminal.yellow('Autor:')} {board.author or '-'}",
            f"{terminal.yellow('Lizenz:')} {board.license or '-'}",
        )
    )
    print(f"{indent}{metadata}")

    processors = [
        processor for processor in board.processors if processor.managed_cores
    ]
    if not processors:
        print(f"{indent}{terminal.cyan('CPU:')} -  {terminal.yellow('Kerne:')} -")
        return

    for processor in processors:
        cpu = f"{processor.display_name:<{CPU_COLUMN}}"
        cores = " ".join(core.display_name for core in processor.managed_cores)
        print(
            f"{indent}{terminal.cyan('CPU:')} {cpu} "
            f"{terminal.yellow('Kerne:')} {cores}"
        )
