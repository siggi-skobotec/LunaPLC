"""Entry point for ``python -m scripts.luna``."""

from __future__ import annotations

import sys
from collections.abc import Sequence

from . import __version__
from .boards import BoardDatabase, BoardDatabaseError
from .cli import dispatch, parse_arguments
from .config import ConfigError, load_config
from .context import ContextError, RuntimeContext


def main(argv: Sequence[str] | None = None) -> int:
    arguments = list(sys.argv[1:] if argv is None else argv)

    # Parse first so command help works without loading the workspace or cache.
    namespace = parse_arguments(arguments)
    force_board_refresh = bool(getattr(namespace, "refresh_boards", False))

    try:
        context = RuntimeContext.from_environment()
        if namespace.command == 'flash-file':
            # No last-build configuration or board-tree scan for prepared images.
            return dispatch(namespace, None, context)
        config = load_config(context.config_file)
        board_database = BoardDatabase.load(
            repository=context.repository,
            cache_file=context.board_cache_file,
            force_refresh=force_board_refresh,
        )
    except (ContextError, ConfigError, BoardDatabaseError) as error:
        print(f"[Luna:error] {error}", file=sys.stderr)
        return 2

    print(f"Luna-PLC manager {__version__} started successfully.")
    if force_board_refresh:
        print(" + Luna board database reloaded")
    print(f" + usable Luna boards: {len(board_database)}")

    _ = config
    return dispatch(namespace, board_database, context)


if __name__ == "__main__":
    raise SystemExit(main())
