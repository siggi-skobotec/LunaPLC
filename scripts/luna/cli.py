"""Command-line parser and dispatcher for LunaRTOS management commands."""

from __future__ import annotations

import argparse
from collections.abc import Sequence
from typing import Any

from .boards import BoardDatabase
from .commands import build_firmware, info_board, list_boards
from .context import RuntimeContext
from .terminal import Terminal


def create_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="luna.py",
        description="LunaRTOS project and board management",
    )
    parser.add_argument(
        "--no-color",
        action="store_true",
        help="disable colored terminal output",
    )

    commands = parser.add_subparsers(dest="command", metavar="COMMAND")

    list_parser = commands.add_parser(
        "list",
        help="list all usable Luna boards",
        description=(
            "List all Luna boards found below src/apps. A directory is usable "
            "when it contains a luna_board.xml descriptor."
        ),
        epilog=(
            "Examples:\n"
            "  luna.py list\n"
            "  luna.py list --refresh\n"
            "  luna.py --no-color list"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    list_parser.add_argument(
        "-r",
        "--refresh",
        dest="refresh_boards",
        action="store_true",
        help="ignore the board cache and parse every luna_board.xml again",
    )
    list_parser.set_defaults(handler=_run_list)

    info_parser = commands.add_parser(
        "info",
        help="show build-relevant information for one Luna board",
        description=(
            "Show the selected board, its Luna-managed processors and cores, "
            "and ready-to-copy build commands."
        ),
        epilog=(
            "Examples:\n"
            "  luna.py info L260007_V40\n"
            "  luna.py info L260007_V40 --refresh\n"
            "  luna.py --no-color info L260007_V40"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    info_parser.add_argument("board", metavar="BOARD_ID", help="unique Luna board ID")
    info_parser.add_argument(
        "-r",
        "--refresh",
        dest="refresh_boards",
        action="store_true",
        help="ignore the board cache and parse every luna_board.xml again",
    )
    info_parser.set_defaults(handler=_run_info)

    build_parser = commands.add_parser(
        "build",
        help="build one Luna firmware target",
        description=(
            "Build one Luna-managed processor core, or use TARGET=full to "
            "build MCUboot and every Luna-managed core as one Sysbuild project."
        ),
        epilog=(
            "Examples:\n"
            "  luna.py build L260007_V40 MCXA156_0 C0_M33F\n"
            "  luna.py build L260009_V10 N947a full\n"
            "  luna.py build L260009_V10 N947a C0_M33F --dry-run"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    build_parser.add_argument("board", metavar="BOARD_ID", help="unique Luna board ID")
    build_parser.add_argument(
        "processor",
        metavar="PROCESSOR_ID",
        help="processor ID from luna_board.xml",
    )
    build_parser.add_argument(
        "target",
        metavar="CORE_ID|full",
        help=("Luna-managed core ID, or 'full' for bootloader and all "
              "Luna-managed MCU cores"),
    )
    build_parser.add_argument(
        "--dry-run",
        action="store_true",
        help="validate and print the West command without building",
    )
    build_parser.add_argument(
        "-r",
        "--refresh",
        dest="refresh_boards",
        action="store_true",
        help="ignore the board cache and parse every luna_board.xml again",
    )
    build_parser.set_defaults(handler=_run_build)
    return parser


def parse_arguments(arguments: Sequence[str]) -> argparse.Namespace:
    """Parse Luna manager arguments before expensive project data is loaded."""
    return create_parser().parse_args(list(arguments))


def dispatch(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    context: RuntimeContext,
    config: dict[str, Any],
) -> int:
    handler = getattr(namespace, "handler", None)
    if handler is None:
        return 0

    terminal = Terminal(force_color=False if namespace.no_color else None)
    return int(handler(namespace, board_database, context, config, terminal))


def _run_list(
    _namespace: argparse.Namespace,
    board_database: BoardDatabase,
    _context: RuntimeContext,
    _config: dict[str, Any],
    terminal: Terminal,
) -> int:
    return list_boards.run(board_database, terminal)


def _run_info(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    _context: RuntimeContext,
    _config: dict[str, Any],
    terminal: Terminal,
) -> int:
    return info_board.run(namespace.board, board_database, terminal)


def _run_build(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    context: RuntimeContext,
    _config: dict[str, Any],
    terminal: Terminal,
) -> int:
    return build_firmware.run(
        namespace.board,
        namespace.processor,
        namespace.target,
        board_database,
        context,
        terminal,
        dry_run=namespace.dry_run,
    )
