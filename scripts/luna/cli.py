"""Command-line parser and dispatcher for Luna-PLC management commands."""

from __future__ import annotations

import argparse
import sys
from collections.abc import Sequence

from .boards import BoardDatabase
from .commands import build_firmware, flash_firmware, info_board, list_boards, monitor
from .commands.build_directory import workspace_build_lock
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
            "identifiers, prepare that target and then flash it. Luna saves "
            "relocated build directories as backups before rebuilding. If "
            "the existing contents or target are unclear, Luna asks first."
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
        "-r", "--runner", help="select a flash runner configured for the board",
    )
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

    direct = commands.add_parser('flash-file',
        help='flash a prepared Intel HEX with LinkServer; no West or build',
        description='Program exactly the addresses in a HEX file. No project/signature compatibility check. '
                    'Use a full image for a fresh MCU; an application-only image requires its bootloader.')
    direct.add_argument('image', help='Intel HEX file, relative to the workspace or absolute')
    direct.add_argument('--device', required=True, help='LinkServer target name, e.g. MCXA156')
    direct.add_argument('--probe', help='probe serial or quoted index, e.g. "#1"; omit for a single probe')
    direct.add_argument('--linkserver', help='LinkServer executable (default: PATH or /usr/local/LinkServer/LinkServer)')
    direct.add_argument('--dry-run', action='store_true', help='validate HEX and print command; no device access')
    from .commands.flash_file import run as flash_file
    direct.set_defaults(handler=flash_file)

    monitor_parser = commands.add_parser(
        "monitor",
        help="serve the local UART monitor web interface",
        description=(
            "Open one Luna Monitor UART and serve live diagnostics and "
            "L260009 sensor controls on the loopback interface."
        ),
        epilog=(
            "Examples:\n"
            "  luna.py monitor\n"
            "  luna.py monitor /dev/serial/by-id/usb-example\n"
            "  luna.py monitor /dev/ttyUSB0 --http-port 8081 --open-browser"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    monitor_parser.add_argument("port", nargs="?", default="/dev/ttyUSB0", metavar="UART")
    monitor_parser.add_argument("--baud", type=int, default=115200)
    monitor_parser.add_argument("--http-port", type=int, default=8080)
    monitor_parser.add_argument("--open-browser", action="store_true")
    monitor_parser.add_argument("--update-port", help="separate application SMP UART/USB port")
    monitor_parser.set_defaults(handler=_run_monitor)

    diagnose = commands.add_parser("monitor-test", help="read-only HTTP diagnostics alongside the browser")
    diagnose.add_argument("--url", default="http://127.0.0.1:8080")
    diagnose.add_argument("--duration", type=float, default=600)
    diagnose.add_argument("--interval", type=float, default=1)
    diagnose.add_argument("--timeout", type=float, default=2)
    diagnose.set_defaults(handler=_run_monitor_test)

    update = commands.add_parser("update", help="inspect/apply signed firmware via application SMP USB")
    update.add_argument("port")
    update.add_argument("image")
    update.add_argument("--public-key", required=True)
    update.add_argument("--expert", action="store_true")
    update.add_argument("--apply", action="store_true")
    update.set_defaults(handler=_run_update)

    export = commands.add_parser(
        "export-update", help="verify and export a build's signed application BIN (no device access)")
    export.add_argument("image", help="native build output, e.g. build/C0_M33F/zephyr/zephyr.signed.bin")
    export.add_argument("--output", required=True, help="new .bin path; existing files are never overwritten")
    export.add_argument("--public-key", help="trusted PEM verification key; default: L260007 development public key")
    from .commands.export_update import run as export_update
    export.set_defaults(handler=export_update)

    return parser


def _run_update(namespace, _board_database, context, terminal) -> int:
    from .firmware_update import main
    # Stage 0 runs the manager in the repository, not the workspace where the
    # user invokes luna.py. Resolve artifact paths against its explicit context.
    args = [namespace.port, str(context.workspace / namespace.image),
            "--public-key", str(context.workspace / namespace.public_key)]
    if namespace.expert:
        args.append("--expert")
    if namespace.apply:
        args.append("--apply")
    try:
        return main(args)
    except (OSError, ValueError, RuntimeError) as error:
        print(terminal.red(str(error)))
        return 2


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
    if namespace.command in {"build", "flash"} and not namespace.dry_run:
        try:
            with workspace_build_lock(context.config_file.parent / "build.lock"):
                return int(handler(namespace, board_database, context, terminal))
        except OSError as error:
            print(f"[Luna:error] {error}", file=sys.stderr)
            return 2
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
        runner=namespace.runner,
    )


def _run_monitor_test(namespace, _board_database, _context, terminal) -> int:
    from .monitor_http_test import run
    try:
        return run(namespace.url, namespace.duration, namespace.interval, namespace.timeout)
    except ValueError as error:
        print(terminal.red(str(error)))
        return 2


def _run_monitor(
    namespace: argparse.Namespace,
    _board_database: BoardDatabase,
    context: RuntimeContext,
    terminal: Terminal,
) -> int:
    if namespace.baud <= 0 or not 0 <= namespace.http_port <= 65535:
        print(terminal.red("Monitor baud must be positive and HTTP port must be 0..65535."))
        return 2
    return monitor.run(
        namespace.port,
        namespace.baud,
        "127.0.0.1",
        namespace.http_port,
        namespace.open_browser,
        context,
        terminal,
        update_port=namespace.update_port,
    )
