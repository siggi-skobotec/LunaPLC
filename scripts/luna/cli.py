"""Command-line parser and dispatcher for Luna-PLC management commands."""

from __future__ import annotations

import argparse
from collections.abc import Sequence

from .boards import BoardDatabase
from .commands import build_firmware, flash_firmware, info_board, list_boards
from .context import RuntimeContext
from .terminal import Terminal


def create_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="luna.py",
        description="Luna-PLC project and board management",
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
        help="show details and build targets for one Luna board",
        description="Show processors, managed cores and build commands.",
    )
    info_parser.add_argument("board", metavar="BOARD_ID")
    info_parser.set_defaults(handler=_run_info)

    build_parser = commands.add_parser(
        "build",
        help="build firmware for one board target",
        description="Build one core or the complete MCU firmware.",
        epilog=(
            "Examples:\n"
            "  luna.py build L260007_V40 MCXA156_0 C0_M33F\n"
            "  luna.py build L260007_V40 MCXA156_0 full"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    build_parser.add_argument("board", metavar="BOARD_ID")
    build_parser.add_argument("processor", metavar="PROCESSOR_ID")
    build_parser.add_argument("target", metavar="TARGET")
    build_parser.add_argument(
        "--dry-run",
        action="store_true",
        help="validate and print the West command without executing it",
    )
    build_parser.set_defaults(handler=_run_build)

    flash_parser = commands.add_parser(
        "flash",
        help="flash the last build or an explicitly selected target",
        description=(
            "Without identifiers, flash the last successful build. With "
            "identifiers, prepare that target using West's automatic pristine "
            "check and then flash it."
        ),
        epilog=(
            "Examples:\n"
            "  luna.py flash\n"
            "  luna.py flash -v\n"
            "  luna.py flash -vvvv\n"
            "  luna.py flash L260007_V40 MCXA156_0 C0_M33F\n"
            "  luna.py flash -vvvv L260007_V40 MCXA156_0 full"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    flash_parser.add_argument("board", metavar="BOARD_ID", nargs="?")
    flash_parser.add_argument("processor", metavar="PROCESSOR_ID", nargs="?")
    flash_parser.add_argument("target", metavar="TARGET", nargs="?")
    flash_parser.add_argument(
        "-v",
        "--verbose",
        dest="verbosity",
        action="count",
        default=0,
        help=(
            "increase West verbosity; repeat for more details "
            "(for example -vvvv)"
        ),
    )
    flash_parser.add_argument(
        "--dry-run",
        action="store_true",
        help="validate and print the West command(s) without executing them",
    )
    flash_parser.set_defaults(handler=_run_flash)

    return parser


def parse_arguments(arguments: Sequence[str]) -> argparse.Namespace:
    """Parse manager arguments before expensive project data is loaded."""
    return create_parser().parse_args(list(arguments))


def dispatch(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    context: RuntimeContext,
) -> int:
    handler = getattr(namespace, "handler", None)
    if handler is None:
        return 0

    terminal = Terminal(force_color=False if namespace.no_color else None)
    return int(handler(namespace, board_database, context, terminal))


def _run_list(
    _namespace: argparse.Namespace,
    board_database: BoardDatabase,
    _context: RuntimeContext,
    terminal: Terminal,
) -> int:
    return list_boards.run(board_database, terminal)


def _run_info(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    _context: RuntimeContext,
    terminal: Terminal,
) -> int:
    return info_board.run(namespace.board, board_database, terminal)


def _run_build(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    context: RuntimeContext,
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


def _run_flash(
    namespace: argparse.Namespace,
    board_database: BoardDatabase,
    context: RuntimeContext,
    terminal: Terminal,
) -> int:
    return flash_firmware.run(
        namespace.board,
        namespace.processor,
        namespace.target,
        board_database,
        context,
        terminal,
        dry_run=namespace.dry_run,
        verbosity=namespace.verbosity,
    )
