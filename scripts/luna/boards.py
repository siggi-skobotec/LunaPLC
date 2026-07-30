"""Discovery, XML parsing, and persistent cache of LunaRTOS boards."""

from __future__ import annotations

import contextlib
import json
import os
import re
import subprocess
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Iterator, Mapping


BOARD_CACHE_SCHEMA = 4
BOARD_DESCRIPTOR = "luna_board.xml"
DEFAULT_LICENSE = "Proprietär"


class BoardDatabaseError(RuntimeError):
    """Raised when the Luna board database cannot be created or loaded."""


@dataclass(frozen=True, slots=True)
class CoreRecord:
    """Build-relevant information about one processor core."""

    identifier: str
    name: str
    architecture: str
    has_fpu: bool
    external: bool
    build_management: str | None
    software: str | None
    description: str
    zephyr_cluster: str | None

    @property
    def short_architecture(self) -> str:
        architecture = self.architecture.strip()
        architecture = re.sub(r"^ARM\s+", "", architecture, flags=re.IGNORECASE)
        architecture = re.sub(r"^Cortex-", "", architecture, flags=re.IGNORECASE)
        architecture = architecture.replace(" ", "")
        if self.has_fpu and architecture and not architecture.upper().endswith("F"):
            architecture += "F"
        return architecture or "unknown"

    @property
    def display_name(self) -> str:
        return f"{_core_slot(self.name, self.identifier)}:{self.short_architecture}"

    def to_cache(self) -> dict[str, Any]:
        return {
            "identifier": self.identifier,
            "name": self.name,
            "architecture": self.architecture,
            "has_fpu": self.has_fpu,
            "external": self.external,
            "build_management": self.build_management,
            "software": self.software,
            "description": self.description,
            "zephyr_cluster": self.zephyr_cluster,
        }

    @classmethod
    def from_cache(cls, data: Mapping[str, Any]) -> "CoreRecord":
        return cls(
            identifier=_required_string(data, "identifier"),
            name=_required_string(data, "name"),
            architecture=_required_string(data, "architecture"),
            has_fpu=bool(data.get("has_fpu", False)),
            external=bool(data.get("external", False)),
            build_management=_optional_string(data.get("build_management")),
            software=_optional_string(data.get("software")),
            description=str(data.get("description", "")),
            zephyr_cluster=_optional_string(data.get("zephyr_cluster")),
        )


@dataclass(frozen=True, slots=True)
class ProcessorRecord:
    """One processor, including processors located on plug-in modules."""

    identifier: str
    vendor: str
    family: str
    model: str
    role: str
    description: str
    zephyr_soc: str
    zephyr_primary_core: str | None
    module_identifier: str | None
    module_model: str | None
    cores: tuple[CoreRecord, ...]

    @property
    def display_name(self) -> str:
        values: list[str] = []
        for value in (self.family, self.model):
            value = value.strip()
            if value and value.casefold() not in {item.casefold() for item in values}:
                values.append(value)
        return " ".join(values) or self.model or self.identifier

    @property
    def managed_cores(self) -> tuple[CoreRecord, ...]:
        """Cores Luna may address; externally managed cores are omitted."""
        return tuple(
            core
            for core in self.cores
            if not core.external and core.build_management == "luna"
        )

    def to_cache(self) -> dict[str, Any]:
        return {
            "identifier": self.identifier,
            "vendor": self.vendor,
            "family": self.family,
            "model": self.model,
            "role": self.role,
            "description": self.description,
            "zephyr_soc": self.zephyr_soc,
            "zephyr_primary_core": self.zephyr_primary_core,
            "module_identifier": self.module_identifier,
            "module_model": self.module_model,
            "cores": [core.to_cache() for core in self.cores],
        }

    @classmethod
    def from_cache(cls, data: Mapping[str, Any]) -> "ProcessorRecord":
        raw_cores = data.get("cores", [])
        if not isinstance(raw_cores, list):
            raise ValueError("invalid processor cores")
        return cls(
            identifier=_required_string(data, "identifier"),
            vendor=str(data.get("vendor", "")),
            family=str(data.get("family", "")),
            model=str(data.get("model", "")),
            role=str(data.get("role", "")),
            description=str(data.get("description", "")),
            zephyr_soc=str(data.get("zephyr_soc", "")),
            zephyr_primary_core=_optional_string(
                data.get("zephyr_primary_core")
            ),
            module_identifier=_optional_string(data.get("module_identifier")),
            module_model=_optional_string(data.get("module_model")),
            cores=tuple(CoreRecord.from_cache(core) for core in raw_cores),
        )


@dataclass(slots=True)
class BoardRecord:
    """Parsed information about one Luna board."""

    identifier: str
    directory: Path
    descriptor: Path
    revision: str
    company: str
    author: str
    summary: str
    description: str
    license: str
    processors: tuple[ProcessorRecord, ...] = ()
    warnings: tuple[str, ...] = ()
    details: dict[str, Any] = field(default_factory=dict)

    def to_cache(self, repository: Path) -> dict[str, Any]:
        return {
            "identifier": self.identifier,
            "directory": self.directory.relative_to(repository).as_posix(),
            "descriptor": self.descriptor.relative_to(repository).as_posix(),
            "revision": self.revision,
            "company": self.company,
            "author": self.author,
            "summary": self.summary,
            "description": self.description,
            "license": self.license,
            "processors": [processor.to_cache() for processor in self.processors],
            "warnings": list(self.warnings),
            "details": self.details,
        }

    @classmethod
    def from_cache(
        cls,
        data: Mapping[str, Any],
        repository: Path,
    ) -> "BoardRecord":
        directory = _required_string(data, "directory")
        descriptor = _required_string(data, "descriptor")
        raw_processors = data.get("processors", [])
        raw_warnings = data.get("warnings", [])
        details = data.get("details", {})
        if not isinstance(raw_processors, list):
            raise ValueError("invalid board processors")
        if not isinstance(raw_warnings, list):
            raise ValueError("invalid board warnings")
        if not isinstance(details, dict):
            raise ValueError("invalid board details")

        return cls(
            identifier=_required_string(data, "identifier"),
            directory=(repository / directory).resolve(),
            descriptor=(repository / descriptor).resolve(),
            revision=str(data.get("revision", "")),
            company=str(data.get("company", "")),
            author=str(data.get("author", "")),
            summary=str(data.get("summary", "")),
            description=str(data.get("description", "")),
            license=str(data.get("license", DEFAULT_LICENSE)),
            processors=tuple(
                ProcessorRecord.from_cache(processor) for processor in raw_processors
            ),
            warnings=tuple(str(warning) for warning in raw_warnings),
            details=dict(details),
        )


@dataclass(slots=True)
class BoardDatabase:
    """Dictionary-like collection of all usable Luna boards."""

    boards: dict[str, BoardRecord]
    repository_revision: str | None
    inventory: list[dict[str, Any]]
    cache_rebuilt: bool = False

    def __len__(self) -> int:
        return len(self.boards)

    def __iter__(self) -> Iterator[str]:
        return iter(self.boards)

    def __contains__(self, identifier: object) -> bool:
        return identifier in self.boards

    def __getitem__(self, identifier: str) -> BoardRecord:
        return self.boards[identifier]

    def get(self, identifier: str) -> BoardRecord | None:
        return self.boards.get(identifier)

    def values(self) -> Iterator[BoardRecord]:
        return iter(self.boards.values())

    @classmethod
    def load(
        cls,
        repository: Path,
        cache_file: Path,
        *,
        force_refresh: bool = False,
    ) -> "BoardDatabase":
        repository = repository.resolve()
        apps_directory = repository / "src" / "apps"

        if not apps_directory.is_dir():
            raise BoardDatabaseError(
                f"Luna application directory does not exist: {apps_directory}"
            )

        inventory = _scan_inventory(apps_directory, repository)
        repository_revision = _read_repository_revision(repository)
        cached = _load_cache(cache_file)

        if not force_refresh and _cache_matches(
            cached, inventory, repository_revision
        ):
            try:
                boards = {
                    identifier: BoardRecord.from_cache(data, repository)
                    for identifier, data in cached["boards"].items()
                }
            except (KeyError, TypeError, ValueError, OSError):
                boards = _build_board_records(inventory, repository)
            else:
                return cls(
                    boards=boards,
                    repository_revision=repository_revision,
                    inventory=inventory,
                    cache_rebuilt=False,
                )
        else:
            boards = _build_board_records(inventory, repository)

        database = cls(
            boards=boards,
            repository_revision=repository_revision,
            inventory=inventory,
            cache_rebuilt=True,
        )
        database.save(cache_file, repository)
        return database

    def save(self, cache_file: Path, repository: Path) -> None:
        payload = {
            "schema": BOARD_CACHE_SCHEMA,
            "repository_revision": self.repository_revision,
            "inventory": self.inventory,
            "boards": {
                identifier: board.to_cache(repository)
                for identifier, board in sorted(self.boards.items())
            },
        }
        _save_cache(cache_file, payload)


def _scan_inventory(apps_directory: Path, repository: Path) -> list[dict[str, Any]]:
    """Return a cheap signature of directories containing luna_board.xml."""
    inventory: list[dict[str, Any]] = []

    try:
        children = sorted(apps_directory.iterdir(), key=lambda path: path.name.casefold())
    except OSError as error:
        raise BoardDatabaseError(
            f"Could not inspect Luna application directory {apps_directory}: {error}"
        ) from error

    for directory in children:
        if not directory.is_dir():
            continue
        descriptor = directory / BOARD_DESCRIPTOR
        if not descriptor.is_file():
            continue
        try:
            status = descriptor.stat()
        except OSError as error:
            raise BoardDatabaseError(
                f"Could not inspect Luna board descriptor {descriptor}: {error}"
            ) from error

        inventory.append(
            {
                "directory_identifier": directory.name,
                "directory": directory.relative_to(repository).as_posix(),
                "descriptor": descriptor.relative_to(repository).as_posix(),
                "size": status.st_size,
                "mtime_ns": status.st_mtime_ns,
            }
        )

    return inventory


def _build_board_records(
    inventory: list[dict[str, Any]],
    repository: Path,
) -> dict[str, BoardRecord]:
    boards: dict[str, BoardRecord] = {}

    for item in inventory:
        descriptor = (repository / item["descriptor"]).resolve()
        directory = (repository / item["directory"]).resolve()
        board = _parse_board_descriptor(descriptor, directory)

        if board.identifier in boards:
            other = boards[board.identifier].descriptor
            raise BoardDatabaseError(
                f"Duplicate Luna board identifier {board.identifier!r} in "
                f"{other} and {descriptor}"
            )
        boards[board.identifier] = board

    return boards


def _parse_board_descriptor(descriptor: Path, directory: Path) -> BoardRecord:
    try:
        tree = ET.parse(descriptor)
    except (OSError, ET.ParseError) as error:
        raise BoardDatabaseError(
            f"Could not parse Luna board descriptor {descriptor}: {error}"
        ) from error

    root = tree.getroot()
    if root.tag != "lunaRTOS":
        raise BoardDatabaseError(
            f"Unexpected root element <{root.tag}> in {descriptor}; expected <lunaRTOS>."
        )

    board_element = root.find("board")
    if board_element is None:
        raise BoardDatabaseError(f"Missing <board> element in {descriptor}.")

    identifier = board_element.get("id", "").strip()
    if not identifier:
        raise BoardDatabaseError(f"Board in {descriptor} has no id attribute.")

    warnings: list[str] = []
    if directory.name != identifier:
        warnings.append(
            f"Directory name {directory.name!r} differs from board id {identifier!r}."
        )

    seen_ids: dict[str, str] = {identifier: "board"}
    processors: list[ProcessorRecord] = []

    for processor_element in board_element.findall("processor"):
        processors.append(
            _parse_processor(
                processor_element,
                warnings=warnings,
                seen_ids=seen_ids,
                module_identifier=None,
                module_model=None,
            )
        )

    for module_element in board_element.findall("module"):
        module_identifier = module_element.get("id", "").strip()
        module_model = module_element.get("model", "").strip()
        _register_identifier(
            module_identifier,
            "module",
            warnings,
            seen_ids,
            allow_missing=False,
        )
        for processor_element in module_element.findall("processor"):
            processors.append(
                _parse_processor(
                    processor_element,
                    warnings=warnings,
                    seen_ids=seen_ids,
                    module_identifier=module_identifier or None,
                    module_model=module_model or None,
                )
            )

    license_text = (
        _element_text(board_element, "license")
        or _element_text(board_element, "licence")
        or DEFAULT_LICENSE
    )

    return BoardRecord(
        identifier=identifier,
        directory=directory,
        descriptor=descriptor,
        revision=(
            board_element.get("rev", "").strip()
            or board_element.get("version", "").strip()
        ),
        company=_element_text(board_element, "company"),
        author=_element_text(board_element, "author"),
        summary=_element_text(board_element, "summary"),
        description=_element_text(board_element, "desc"),
        license=license_text,
        processors=tuple(processors),
        warnings=tuple(warnings),
        details={
            "luna_version": root.get(
                "luna-version",
                root.get("luna_version", root.get("version", "")),
            ),
            "schema_version": root.get(
                "schema-version", root.get("schema_version", "")
            ),
        },
    )


def _parse_processor(
    element: ET.Element,
    *,
    warnings: list[str],
    seen_ids: dict[str, str],
    module_identifier: str | None,
    module_model: str | None,
) -> ProcessorRecord:
    identifier = element.get("id", "").strip()
    _register_identifier(
        identifier,
        "processor",
        warnings,
        seen_ids,
        allow_missing=False,
    )

    cores: list[CoreRecord] = []
    for core_element in element.findall("core"):
        core_name = core_element.get("name", "").strip()
        core_identifier = core_element.get("id", "").strip()
        if not core_identifier:
            core_identifier = core_name
            warnings.append(
                f"Core {core_name or '<unnamed>'!r} in processor "
                f"{identifier or '<unnamed>'!r} has no id; using its name temporarily."
            )
        _register_identifier(
            core_identifier,
            "core",
            warnings,
            seen_ids,
            allow_missing=False,
        )

        software_element = core_element.find("software")
        build_management = None
        software = None
        if software_element is not None:
            software = (software_element.text or "").strip() or None
            build_management = _optional_string(
                software_element.get("build-management")
            )

        cores.append(
            CoreRecord(
                identifier=core_identifier,
                name=core_name or core_identifier,
                architecture=_element_text(core_element, "architecture"),
                has_fpu=_parse_bool(_element_text(core_element, "fpu")),
                external=core_element.find("external") is not None,
                build_management=(
                    build_management.casefold() if build_management else None
                ),
                software=software,
                description=core_element.get("desc", "").strip(),
                zephyr_cluster=_optional_string(
                    core_element.get("zephyr-cluster")
                    or core_element.get("zephyr_cluster")
                ),
            )
        )

    return ProcessorRecord(
        identifier=identifier,
        vendor=element.get("vendor", "").strip(),
        family=(
            element.get("family", "").strip()
            or element.get("class", "").strip()
        ),
        model=(
            element.get("model", "").strip()
            or element.get("type", "").strip()
        ),
        role=element.get("role", "").strip(),
        description=element.get("desc", "").strip(),
        zephyr_soc=(
            element.get("zephyr-soc", "").strip()
            or element.get("zephyr_soc", "").strip()
        ),
        zephyr_primary_core=_optional_string(
            element.get("zephyr-primary-core")
            or element.get("zephyr_primary_core")
        ),
        module_identifier=module_identifier,
        module_model=module_model,
        cores=tuple(cores),
    )


def _register_identifier(
    identifier: str,
    kind: str,
    warnings: list[str],
    seen_ids: dict[str, str],
    *,
    allow_missing: bool,
) -> None:
    if not identifier:
        if not allow_missing:
            warnings.append(f"A {kind} element has no id attribute.")
        return
    previous = seen_ids.get(identifier)
    if previous is not None:
        warnings.append(
            f"Identifier {identifier!r} is used more than once "
            f"({previous} and {kind})."
        )
    else:
        seen_ids[identifier] = kind


def _element_text(parent: ET.Element, tag: str) -> str:
    element = parent.find(tag)
    if element is None or element.text is None:
        return ""
    return " ".join(element.text.split())


def _parse_bool(value: str) -> bool:
    return value.strip().casefold() in {"1", "true", "yes", "on"}


def _core_slot(name: str, identifier: str) -> str:
    for value in (name, identifier):
        match = re.search(r"(?:^|_)(C\d+)(?:_|$)", value, flags=re.IGNORECASE)
        if match:
            return match.group(1).upper()
    return name or identifier


def _required_string(data: Mapping[str, Any], name: str) -> str:
    value = data.get(name)
    if not isinstance(value, str) or not value:
        raise ValueError(f"invalid {name}")
    return value


def _optional_string(value: Any) -> str | None:
    if value is None:
        return None
    text = str(value).strip()
    return text or None


def _read_repository_revision(repository: Path) -> str | None:
    try:
        result = subprocess.run(
            ["git", "-C", str(repository), "rev-parse", "HEAD"],
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            check=False,
        )
    except OSError:
        return None

    revision = result.stdout.strip()
    return revision if result.returncode == 0 and revision else None


def _load_cache(cache_file: Path) -> dict[str, Any] | None:
    try:
        data = json.loads(cache_file.read_text(encoding="utf-8"))
    except (FileNotFoundError, OSError, json.JSONDecodeError):
        return None
    return data if isinstance(data, dict) else None


def _cache_matches(
    cached: dict[str, Any] | None,
    inventory: list[dict[str, Any]],
    repository_revision: str | None,
) -> bool:
    if cached is None or cached.get("schema") != BOARD_CACHE_SCHEMA:
        return False
    if cached.get("repository_revision") != repository_revision:
        return False
    if cached.get("inventory") != inventory:
        return False

    boards = cached.get("boards")
    if not isinstance(boards, dict):
        return False
    return len(boards) == len(inventory)


def _save_cache(cache_file: Path, payload: dict[str, Any]) -> None:
    cache_file.parent.mkdir(parents=True, exist_ok=True)
    temporary = cache_file.with_name(f".{cache_file.name}.{os.getpid()}.tmp")

    try:
        with temporary.open("x", encoding="utf-8", newline="\n") as output:
            json.dump(payload, output, indent=2, sort_keys=True, ensure_ascii=False)
            output.write("\n")
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, cache_file)
    except OSError as error:
        raise BoardDatabaseError(
            f"Could not write Luna board cache {cache_file}: {error}"
        ) from error
    finally:
        with contextlib.suppress(OSError):
            temporary.unlink()
