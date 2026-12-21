"""Implementation of ``luna.py build BOARD_ID PROCESSOR_ID TARGET``."""

from __future__ import annotations

import contextlib
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

from ..boards import BoardDatabase, BoardRecord, CoreRecord, ProcessorRecord
from ..config import BuildSelection, ConfigError, save_last_build
from ..context import RuntimeContext
from ..terminal import Terminal
from . import build_directory


FULL_TARGET = "full"
GENERATED_SYSBUILD_SCHEMA = 1


@dataclass(frozen=True, slots=True)
class SysbuildImage:
    """One additional Luna core included as a Sysbuild domain."""

    application_name: str
    core: CoreRecord
    zephyr_board: str
    source_directory: Path
    application_file: Path


@dataclass(frozen=True, slots=True)
class ResolvedBuildTarget:
    """Validated paths and identifiers required for one West build."""

    board: BoardRecord
    processor: ProcessorRecord
    core: CoreRecord | None
    zephyr_root_core: CoreRecord
    target_identifier: str
    zephyr_board: str
    source_directory: Path
    application_file: Path
    build_directory: Path
    board_root: Path
    sysbuild: bool
    sysbuild_images: tuple[SysbuildImage, ...] = ()
    sysbuild_image_file: Path | None = None
    aggregate_hex_file: Path | None = None

    @property
    def display_target(self) -> str:
        if self.sysbuild:
            return "full MCU firmware (bootloader and all Luna-managed cores)"
        assert self.core is not None
        return f"{self.core.display_name} ({self.core.identifier})"

    @property
    def all_full_build_cores(self) -> tuple[CoreRecord, ...]:
        if not self.sysbuild:
            return ()
        return (self.zephyr_root_core,) + tuple(
            image.core for image in self.sysbuild_images
        )


def run(
    board_identifier: str,
    processor_identifier: str,
    target_identifier: str,
    board_database: BoardDatabase,
    context: RuntimeContext,
    terminal: Terminal,
    *,
    dry_run: bool = False,
) -> int:
    """Validate and build one Luna firmware target."""
    try:
        target = resolve_build_target(
            board_identifier,
            processor_identifier,
            target_identifier,
            board_database,
            context,
        )
        issue = build_directory.inspect(
            target.build_directory, target.source_directory, target.zephyr_board, target.sysbuild,
        )
    except (OSError, ValueError) as error:
        print(f"[Luna:error] {error}", file=sys.stderr)
        return 2

    command = create_west_build_command(target)

    print(f" + build board: {target.board.identifier}")
    print(f" + processor: {target.processor.identifier}")
    print(f" + target: {target.display_target}")
    print(f" + Zephyr board: {target.zephyr_board}")
    if target.sysbuild:
        print(f" + Sysbuild root core: {target.zephyr_root_core.identifier}")
        print(
            " + included cores: "
            + ", ".join(core.identifier for core in target.all_full_build_cores)
        )
        for image in target.sysbuild_images:
            print(
                f"   - {image.core.identifier}: {image.zephyr_board} "
                f"({image.source_directory})"
            )
    print(f" + source: {target.source_directory}")
    print(f" + build directory: {target.build_directory}")
    if dry_run:
        if issue:
            print(f"[Luna:warning] {issue.detail}", file=sys.stderr)
        print(f" + command: {terminal.bright_green(_format_command(command))}")
        if target.sysbuild_image_file is not None:
            print(f" + generated Sysbuild file: {target.sysbuild_image_file}")
        return 0

    try:
        if issue and not build_directory.repair(target.build_directory, issue):
            return 2
        prepare_build_target(target)
    except (OSError, ValueError) as error:
        print(f"[Luna:error] Could not prepare build directory {target.build_directory}: {error}", file=sys.stderr)
        return 2

    try:
        completed = subprocess.run(
            command,
            cwd=context.repository,
            check=False,
        )
    except OSError as error:
        print(f"[Luna:error] Could not start West: {error}", file=sys.stderr)
        return 2

    if completed.returncode != 0:
        print(
            f"[Luna:error] Firmware build failed with exit code "
            f"{completed.returncode}.",
            file=sys.stderr,
        )
        return int(completed.returncode or 1)

    if target.sysbuild:
        _create_aggregate_full_hex(target, context)
        try:
            _create_firmware_bundle(target)
        except (OSError, ValueError) as error:
            print(f"[Luna:error] Firmware set export failed: {error}", file=sys.stderr)
            return 2

    selection = create_build_selection(target, context)
    try:
        save_last_build(context.config_file, selection)
    except ConfigError as error:
        print(
            f"[Luna:warning] Build succeeded, but the selection could not be "
            f"saved: {error}",
            file=sys.stderr,
        )
        return 0

    print(" + firmware build completed successfully")
    if target.sysbuild:
        print(" + all Luna-managed MCU cores were built as Sysbuild domains")
        if target.aggregate_hex_file and target.aggregate_hex_file.is_file():
            print(f" + combined production image: {target.aggregate_hex_file}")
        else:
            print(
                " + no single combined HEX was created; the Sysbuild output "
                "remains flashable as a multi-domain build"
            )
    print(" + build selection stored for the next flash command")
    return 0


def _create_firmware_bundle(target: ResolvedBuildTarget) -> None:
    """Export opted-in coherent signed application sets, excluding MCUboot."""
    from ..firmware_bundle import create_bundle
    domains = (target.source_directory.name,) + tuple(
        image.application_name for image in target.sysbuild_images)
    config = target.build_directory / domains[0] / "zephyr" / ".config"
    if not config.is_file() or "--custom-tlv-file 0xa1 " not in config.read_text():
        return
    output = target.build_directory / "luna-update.lunafw"
    # Never retain an older package when this build's set fails validation.
    output.unlink(missing_ok=True)
    payloads = tuple((target.build_directory / domain / "zephyr" / "zephyr.signed.bin").read_bytes()
                     for domain in domains)
    bundle = create_bundle(payloads)
    temporary = output.with_suffix(".tmp")
    temporary.write_bytes(bundle)
    temporary.replace(output)
    print(f" + signed firmware set: {output}")
    # A factory image must also clear obsolete swap trailers and journal state.
    # Use the board's generated Devicetree range, never an inferred MCU capacity.
    layout_file = target.build_directory / "mcuboot" / "luna-factory-flash.json"
    if layout_file.is_file() and target.aggregate_hex_file:
        import json
        from intelhex import IntelHex
        layout = json.loads(layout_file.read_text())
        address, size = layout["address"], layout["size"]
        if (type(address) is not int or type(size) is not int or
                address < 0 or size <= 0 or size > 16 * 1024 * 1024 or address + size > 2**32):
            raise ValueError("Invalid factory flash range")
        original = IntelHex(str(target.aggregate_hex_file))
        for start, end in original.segments():
            if start < address or end > address + size:
                raise ValueError("Factory image contains data outside declared flash")
        factory = IntelHex()
        factory.frombytes(bytes([0xff]) * size, offset=address)
        factory.merge(original, overlap="replace")
        factory.write_hex_file(str(target.aggregate_hex_file))


def resolve_build_target(
    board_identifier: str,
    processor_identifier: str,
    target_identifier: str,
    board_database: BoardDatabase,
    context: RuntimeContext,
) -> ResolvedBuildTarget:
    """Resolve and validate identifiers without running external commands."""
    board = board_database.get(board_identifier)
    if board is None:
        matches = _matching_identifiers(board_identifier, board_database)
        suffix = f" Matching boards: {', '.join(matches)}." if matches else ""
        raise ValueError(
            f"Unknown Luna board {board_identifier!r}.{suffix} "
            "Use 'luna.py list' to show available boards."
        )

    processor = _find_processor(board, processor_identifier)
    if processor is None:
        available = [
            item.identifier
            for item in board.processors
            if item.identifier and item.managed_cores
        ]
        available_text = ", ".join(available) or "none"
        raise ValueError(
            f"Unknown or non-buildable processor {processor_identifier!r} for "
            f"board {board.identifier!r}. Available processor IDs: "
            f"{available_text}."
        )

    normalized_target = target_identifier.strip()
    if not normalized_target:
        raise ValueError("The build target must not be empty.")

    sysbuild = normalized_target.casefold() == FULL_TARGET
    core: CoreRecord | None = None

    if sysbuild:
        normalized_target = FULL_TARGET
        zephyr_root_core = _select_sysbuild_root_core(processor)
    else:
        core = _find_core(processor, normalized_target)
        if core is None:
            known_core = next(
                (
                    item
                    for item in processor.cores
                    if item.identifier == normalized_target
                ),
                None,
            )
            if known_core is not None:
                reason = (
                    "is marked external"
                    if known_core.external
                    else "is not managed by Luna"
                )
                raise ValueError(
                    f"Core {normalized_target!r} {reason} and cannot be built "
                    "with this command."
                )

            available = [item.identifier for item in processor.managed_cores]
            available.append(FULL_TARGET)
            raise ValueError(
                f"Unknown build target {normalized_target!r} for processor "
                f"{processor.identifier!r}. Available targets: "
                f"{', '.join(available)}."
            )
        zephyr_root_core = core

    zephyr_board = _resolve_zephyr_board(board, processor, zephyr_root_core)
    source_directory, application_file = _validate_core_application(
        board, processor, zephyr_root_core
    )

    board_root = (context.repository / "src").resolve()
    build_directory = context.repository.parent / "build"

    sysbuild_images: tuple[SysbuildImage, ...] = ()
    sysbuild_image_file: Path | None = None
    aggregate_hex_file: Path | None = None

    if sysbuild:
        images: list[SysbuildImage] = []
        used_names: set[str] = {source_directory.name.casefold(), "mcuboot"}

        for managed_core in processor.managed_cores:
            if managed_core.identifier == zephyr_root_core.identifier:
                continue

            image_source, image_app = _validate_core_application(
                board, processor, managed_core
            )
            image_board = _resolve_zephyr_board(
                board, processor, managed_core
            )
            application_name = _unique_cmake_identifier(
                f"luna_{processor.identifier}_{managed_core.identifier}",
                used_names,
            )
            images.append(
                SysbuildImage(
                    application_name=application_name,
                    core=managed_core,
                    zephyr_board=image_board,
                    source_directory=image_source,
                    application_file=image_app,
                )
            )

        sysbuild_images = tuple(images)
        generated_directory = (
            context.workspace
            / ".luna"
            / "generated"
            / "sysbuild"
            / board.identifier
            / processor.identifier
        ).resolve()
        sysbuild_image_file = generated_directory / "luna_full_images.cmake"
        aggregate_hex_file = build_directory / "luna_full.hex"

    return ResolvedBuildTarget(
        board=board,
        processor=processor,
        core=core,
        zephyr_root_core=zephyr_root_core,
        target_identifier=normalized_target,
        zephyr_board=zephyr_board,
        source_directory=source_directory,
        application_file=application_file,
        build_directory=build_directory,
        board_root=board_root,
        sysbuild=sysbuild,
        sysbuild_images=sysbuild_images,
        sysbuild_image_file=sysbuild_image_file,
        aggregate_hex_file=aggregate_hex_file,
    )


def prepare_build_target(target: ResolvedBuildTarget) -> None:
    """Create generated inputs required before West configures the target."""
    if target.sysbuild:
        _write_sysbuild_image_file(target)


def create_build_selection(
    target: ResolvedBuildTarget,
    context: RuntimeContext,
) -> BuildSelection:
    """Convert a resolved target into its persistent config representation."""
    return BuildSelection(
        board=target.board.identifier,
        processor=target.processor.identifier,
        target=target.target_identifier,
        zephyr_board=target.zephyr_board,
        source_directory=_relative_or_absolute(
            target.source_directory, context.repository
        ),
        build_directory=Path(os.path.relpath(target.build_directory, context.repository)).as_posix(),
        sysbuild=target.sysbuild,
    )


def create_west_build_command(
    target: ResolvedBuildTarget,
    *,
    pristine: str = "always",
) -> list[str]:
    """Create a shell-free West invocation for a validated build target."""
    if pristine not in {"always", "auto", "never"}:
        raise ValueError(f"Unsupported West pristine mode: {pristine!r}")

    command = [
        sys.executable,
        "-m",
        "west",
        "build",
        "-p",
        pristine,
        "-b",
        target.zephyr_board,
        "-d",
        str(target.build_directory),
    ]
    if target.sysbuild:
        command.append("--sysbuild")

    command.extend(
        [
            str(target.source_directory),
            "--",
            f"-DBOARD_ROOT={target.board_root}",
        ]
    )
    if target.sysbuild:
        assert target.sysbuild_image_file is not None
        command.extend(
            [
#                "-DSB_CONFIG_BOOTLOADER_MCUBOOT=y",
                "-DSB_CONFIG_MERGED_HEX_FILES=y",
                f"-DLUNA_SYSBUILD_IMAGE_FILE={target.sysbuild_image_file}",
            ]
        )
    else:
        command.extend(
            [
                "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            ]
        )
    return command


def _write_sysbuild_image_file(target: ResolvedBuildTarget) -> None:
    """Write the generated CMake fragment that adds all secondary cores."""
    path = target.sysbuild_image_file
    if path is None:
        return

    lines = [
        "# Generated by Luna-PLC. Do not edit.",
        f"# schema: {GENERATED_SYSBUILD_SCHEMA}",
        f"# board: {target.board.identifier}",
        f"# processor: {target.processor.identifier}",
        f"# root-core: {target.zephyr_root_core.identifier}",
        "",
    ]

    for image in target.sysbuild_images:
        lines.extend(
            [
                "ExternalZephyrProject_Add(",
                f"  APPLICATION {_cmake_quote(image.application_name)}",
                f"  SOURCE_DIR {_cmake_quote(str(image.source_directory))}",
                f"  BOARD {_cmake_quote(image.zephyr_board)}",
                ")",
                "",
            ]
        )

    _atomic_write(path, "\n".join(lines))


def _create_aggregate_full_hex(
    target: ResolvedBuildTarget,
    context: RuntimeContext,
) -> None:
    """Best-effort merge of all per-board Sysbuild HEX outputs."""
    output = target.aggregate_hex_file
    if output is None:
        return

    merged_hex_files = sorted(target.build_directory.glob("merged_*.hex"))
    merged_hex_files = [path for path in merged_hex_files if path != output]

    if not merged_hex_files:
        print(
            "[Luna:warning] Sysbuild did not create merged_*.hex files. "
            "All domains were built, but no aggregate Luna HEX can be made.",
            file=sys.stderr,
        )
        return

    output.parent.mkdir(parents=True, exist_ok=True)
    with contextlib.suppress(OSError):
        output.unlink()

    if len(merged_hex_files) == 1:
        try:
            shutil.copy2(merged_hex_files[0], output)
        except OSError as error:
            print(
                f"[Luna:warning] Could not create {output}: {error}",
                file=sys.stderr,
            )
        return

    mergehex = _find_mergehex_script(context)
    if mergehex is None:
        print(
            "[Luna:warning] Zephyr mergehex.py was not found. The per-core "
            "Sysbuild HEX files remain available in the build directory.",
            file=sys.stderr,
        )
        return

    command = [
        sys.executable,
        str(mergehex),
        "-o",
        str(output),
        *(str(path) for path in merged_hex_files),
    ]
    completed = subprocess.run(
        command,
        cwd=context.repository,
        check=False,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    if completed.returncode == 0 and output.is_file():
        return

    with contextlib.suppress(OSError):
        output.unlink()
    detail = (completed.stderr or completed.stdout).strip()
    if detail:
        detail = detail.splitlines()[-1]
    else:
        detail = f"mergehex exited with code {completed.returncode}"
    print(
        "[Luna:warning] All Sysbuild domains compiled, but their HEX address "
        f"ranges could not be combined into one file: {detail}",
        file=sys.stderr,
    )
    print(
        "[Luna:warning] A single 'west flash' invocation can still program "
        "the complete multi-domain build.",
        file=sys.stderr,
    )


def _find_mergehex_script(context: RuntimeContext) -> Path | None:
    candidates: list[Path] = []
    zephyr_base = os.environ.get("ZEPHYR_BASE", "").strip()
    if zephyr_base:
        candidates.append(Path(zephyr_base))
    candidates.append(context.workspace / "zephyr")

    for base in candidates:
        script = base.resolve() / "scripts" / "build" / "mergehex.py"
        if script.is_file():
            return script
    return None


def _validate_core_application(
    board: BoardRecord,
    processor: ProcessorRecord,
    core: CoreRecord,
) -> tuple[Path, Path]:
    source_directory = (
        board.directory / processor.identifier / core.identifier
    ).resolve()
    application_file = source_directory / "app.cpp"

    if not source_directory.is_dir():
        raise ValueError(
            f"Build target directory does not exist for core "
            f"{core.identifier!r}: {source_directory}"
        )
    if not application_file.is_file():
        raise ValueError(
            f"Build target for core {core.identifier!r} is missing its "
            f"application file: {application_file}"
        )
    return source_directory, application_file


def _resolve_zephyr_board(
    board: BoardRecord,
    processor: ProcessorRecord,
    core: CoreRecord,
) -> str:
    """Map Luna identifiers to a Zephyr HWMv2 board target."""
    zephyr_soc = processor.zephyr_soc.strip()
    if not zephyr_soc:
        raise ValueError(
            f"Processor {processor.identifier!r} has no 'zephyr-soc' attribute "
            f"in {board.descriptor}."
        )

    cluster = (core.zephyr_cluster or "").strip()
    if len(processor.managed_cores) > 1 and not cluster:
        raise ValueError(
            f"Core {core.identifier!r} of multi-core processor "
            f"{processor.identifier!r} has no 'zephyr-cluster' attribute in "
            f"{board.descriptor}."
        )

    qualifiers = [board.identifier, zephyr_soc]
    if cluster:
        qualifiers.append(cluster)
    return "/".join(qualifiers)


def _select_sysbuild_root_core(processor: ProcessorRecord) -> CoreRecord:
    """Resolve the core used as the Sysbuild main domain."""
    managed_cores = processor.managed_cores
    if not managed_cores:
        raise ValueError(
            f"Processor {processor.identifier!r} has no Luna-managed core."
        )

    requested = processor.zephyr_primary_core
    if not requested:
        return managed_cores[0]

    selected = next(
        (core for core in managed_cores if core.identifier == requested),
        None,
    )
    if selected is None:
        available = ", ".join(core.identifier for core in managed_cores)
        raise ValueError(
            f"Processor {processor.identifier!r} specifies unknown or "
            f"non-buildable zephyr-primary-core {requested!r}. Available "
            f"core IDs: {available}."
        )
    return selected


def _find_processor(
    board: BoardRecord,
    identifier: str,
) -> ProcessorRecord | None:
    return next(
        (
            processor
            for processor in board.processors
            if processor.identifier == identifier and processor.managed_cores
        ),
        None,
    )


def _find_core(
    processor: ProcessorRecord,
    identifier: str,
) -> CoreRecord | None:
    return next(
        (core for core in processor.managed_cores if core.identifier == identifier),
        None,
    )


def _matching_identifiers(
    requested: str,
    board_database: BoardDatabase,
) -> list[str]:
    requested_folded = requested.casefold()
    return sorted(
        (
            identifier
            for identifier in board_database
            if requested_folded in identifier.casefold()
            or identifier.casefold() in requested_folded
        ),
        key=str.casefold,
    )[:5]


def _unique_cmake_identifier(value: str, used_names: set[str]) -> str:
    normalized = re.sub(r"[^A-Za-z0-9_]", "_", value).strip("_")
    if not normalized:
        normalized = "luna_image"
    if normalized[0].isdigit():
        normalized = f"luna_{normalized}"

    candidate = normalized
    suffix = 2
    while candidate.casefold() in used_names:
        candidate = f"{normalized}_{suffix}"
        suffix += 1
    used_names.add(candidate.casefold())
    return candidate


def _cmake_quote(value: str) -> str:
    escaped = value.replace("\\", "/").replace('"', '\\"')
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
    finally:
        with contextlib.suppress(OSError):
            temporary.unlink()


def _relative_or_absolute(path: Path, base: Path) -> str:
    try:
        return path.relative_to(base).as_posix()
    except ValueError:
        return str(path)


def _format_command(command: list[str]) -> str:
    """Return a readable command without invoking a platform shell."""
    return " ".join(_quote_argument(argument) for argument in command)


def _quote_argument(argument: str) -> str:
    if argument and all(
        character.isalnum() or character in "-._/:#=+"
        for character in argument
    ):
        return argument
    return '"' + argument.replace("\\", "\\\\").replace('"', '\\"') + '"'
