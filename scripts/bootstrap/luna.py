#!/usr/bin/env python3
"""LunaRTOS stage-0 bootstrapper.

Download this file into an empty workspace and start it with Python or, on
POSIX systems, directly as ``./luna.py``. It creates its private virtual
environment, retrieves LunaRTOS, prepares West and then delegates to the real
Luna manager stored in the repository.

Repository contract::

    luna-rtos/
      west.yml
      scripts/
        bootstrap/luna.py       # current reference copy of this file
        luna/__main__.py        # preferred manager entry point

"""

from __future__ import annotations

import argparse
import contextlib
import datetime as dt
import hashlib
import importlib.metadata
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import venv
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Sequence


BOOTSTRAP_VERSION = "0.2.3"
BOOTSTRAP_API = 2
STATE_SCHEMA = 1

LUNA_PLC_VERSION = "0.1.3"
LUNA_MANAGEMENT_VERSION = "0.1"

MIN_PYTHON = (3, 10)
MIN_GIT = (2, 30, 0)
MIN_WEST = (1, 4, 0)
WEST_REQUIREMENT = "west>=1.4,<2"

REPOSITORY_URL = "https://codeberg.org/sskoda_skobotec/luna-plc.git"
REPOSITORY_DIR = "luna-plc"
MANIFEST_FILE = "west.yml"
UPDATE_CHECK_DAYS = 7
RESTART_REQUIRED = 75

VERBOSE = False


class BootstrapError(RuntimeError):
    """A bootstrap error which should be displayed without a traceback."""


@dataclass(frozen=True)
class Options:
    workspace: Path
    offline: bool
    no_update_check: bool
    force_update_check: bool
    no_bootstrap_update: bool
    bootstrap_only: bool
    manager_args: tuple[str, ...]

    @property
    def repository(self) -> Path:
        return self.workspace / REPOSITORY_DIR

    @property
    def venv(self) -> Path:
        return self.workspace / ".venv"

    @property
    def state_file(self) -> Path:
        return self.workspace / ".luna" / "bootstrap-state.json"

    @property
    def config_file(self) -> Path:
        return self.workspace / ".luna" / "config.toml"


# ---------------------------------------------------------------------------
# General helpers
# ---------------------------------------------------------------------------


def print_banner() -> None:
    """Print the user-facing Luna-PLC identification once per invocation."""
    if os.environ.get("LUNA_BOOTSTRAP_BANNER_SHOWN") == "1":
        return
    print(
        f"Luna-PLC v{LUNA_PLC_VERSION} by SkoBoTec UG - "
        f"Luna Management Script v{LUNA_MANAGEMENT_VERSION}"
    )
    print("luna.py --help for Bootstrap options and commands")
    print(flush=True)


def info(message: str) -> None:
    print(f"[Luna] {message}", flush=True)


def debug(message: str) -> None:
    if VERBOSE:
        print(f"[Luna:debug] {message}", flush=True)


def warning(message: str) -> None:
    print(f"[Luna:warning] {message}", file=sys.stderr, flush=True)


def fail(message: str) -> BootstrapError:
    return BootstrapError(message)


def canonical(path: Path) -> Path:
    try:
        return path.resolve()
    except OSError:
        return path.absolute()


def numeric_version(text: str) -> tuple[int, int, int]:
    match = re.search(r"(?<!\d)(\d+)(?:\.(\d+))?(?:\.(\d+))?", text)
    if match is None:
        raise fail(f"Cannot parse version from {text!r}.")
    values = tuple(int(value or 0) for value in match.groups())
    return values[0], values[1], values[2]


def version_text(version: Sequence[int]) -> str:
    return ".".join(str(value) for value in version)


def utc_now() -> dt.datetime:
    return dt.datetime.now(dt.timezone.utc)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def run(
    args: Sequence[str | os.PathLike[str]],
    *,
    cwd: Path | None = None,
    env: dict[str, str] | None = None,
    capture: bool = False,
    check: bool = True,
) -> subprocess.CompletedProcess[str]:
    command = [os.fspath(arg) for arg in args]
    debug(
        "Running: "
        + " ".join(repr(arg) if " " in arg else arg for arg in command)
        + (f" (cwd={cwd})" if cwd else "")
    )
    result = subprocess.run(
        command,
        cwd=cwd,
        env=env,
        text=True,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.PIPE if capture else None,
        check=False,
    )
    if check and result.returncode != 0:
        details = (result.stderr or result.stdout or "").strip()
        suffix = f"\n{details}" if details else ""
        raise fail(
            f"Command failed with exit code {result.returncode}: "
            f"{' '.join(command)}{suffix}"
        )
    return result


def load_state(path: Path) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {"schema": STATE_SCHEMA}
    except (OSError, json.JSONDecodeError) as error:
        warning(f"Ignoring unreadable bootstrap cache {path}: {error}")
        return {"schema": STATE_SCHEMA}
    if not isinstance(value, dict) or value.get("schema") != STATE_SCHEMA:
        return {"schema": STATE_SCHEMA}
    return value


def save_state(path: Path, state: dict[str, Any]) -> None:
    state["schema"] = STATE_SCHEMA
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{os.getpid()}.tmp")
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as output:
            json.dump(state, output, indent=2, sort_keys=True)
            output.write("\n")
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, path)
    except OSError as error:
        warning(f"Could not write bootstrap cache: {error}")
    finally:
        with contextlib.suppress(OSError):
            temporary.unlink()



def ensure_config_file(options: Options) -> None:
    """Create the persistent Luna user configuration on first use.

    The bootstrapper only owns the location and initial creation of this file.
    Its contents are managed by the Luna manager. Existing files are never
    overwritten here.
    """
    if options.config_file.exists():
        if not options.config_file.is_file():
            raise fail(f"Luna configuration path is not a file: {options.config_file}")
        return

    options.config_file.parent.mkdir(parents=True, exist_ok=True)
    content = (
        "# Persistent LunaRTOS user configuration.\n"
        "# This file is managed by the Luna command-line tools.\n"
        "schema_version = 1\n\n"
        "[updates]\n"
        f"check_interval_days = {UPDATE_CHECK_DAYS}\n\n"
        "[build]\n"
        "# The last valid build selection will be stored here later.\n"
    )
    temporary = options.config_file.with_name(
        f".{options.config_file.name}.{os.getpid()}.tmp"
    )
    try:
        with temporary.open("x", encoding="utf-8", newline="\n") as output:
            output.write(content)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary, options.config_file)
        info(f"Created Luna configuration: {options.config_file}")
    except FileExistsError:
        # Another process created it between the existence check and write.
        pass
    finally:
        with contextlib.suppress(OSError):
            temporary.unlink()

# ---------------------------------------------------------------------------
# Bootstrap command-line arguments
# ---------------------------------------------------------------------------


# Keep these examples available when luna.py is used in an empty workspace.
COMMAND_HELP = (
    ("list", "List usable Luna boards", "--refresh"),
    ("info", "Show details and build targets for a board", "L260007_V40"),
    ("build", "Build firmware for a board target", "L260007_V40 MCXA156_0 C0_M33F"),
    ("flash", "Flash the last build or an explicitly selected target", ""),
    ("flash-file", "Program a prepared Intel HEX with LinkServer",
     "firmware.full.hex --device MCXA156 --dry-run"),
    ("monitor", "Open the local UART monitor", "/dev/ttyUSB0 --open-browser"),
    ("monitor-test", "Check an active monitor over HTTP", "--duration 30"),
    ("update", "Preview a signed update over USB SMP. Use --apply to install.",
     "/dev/ttyACM0 zephyr.signed.bin --public-key target.pem"),
    ("export-update", "Verify and export a signed application image",
     "build/C0_M33F/zephyr/zephyr.signed.bin --output firmware.signed.bin"),
)


def highlight_command(text: str) -> str:
    if sys.stdout.isatty() and "NO_COLOR" not in os.environ and os.environ.get("TERM") != "dumb":
        return f"\x1b[33m{text}\x1b[0m"
    return text


def command_help() -> str:
    lines = ["Luna commands"]
    for command, description, arguments in COMMAND_HELP:
        column_space = " " * (16 - len(command))
        name = highlight_command(command)
        lines.extend(("", f"  {name}{column_space}{description}"))
        example = f"    ./luna.py {name} {arguments}".rstrip()
        lines.append(example)
    lines.extend((
        "",
        "Use --help after a command to see its options.",
        f"  ./luna.py {highlight_command('build')} --help",
    ))
    return "\n".join(lines)


def parse_options(argv: Sequence[str], script: Path) -> Options | int:
    parser = argparse.ArgumentParser(
        prog=script.name,
        usage=f"%(prog)s [bootstrap options] {highlight_command('[command [arguments ...]]')}",
        add_help=False,
        allow_abbrev=False,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        description=(
            "Prepare the Luna-PLC workspace and pass the requested command to "
            "the Luna manager."
        ),
        epilog=(
            "Place Bootstrap options before the Luna command.\n"
            f"Run ./{script.name} --help {highlight_command('commands')} for commands and examples."
        ),
    )
    bootstrap_options = parser.add_argument_group("Bootstrap options")
    bootstrap_options.add_argument(
        "-h",
        "-help",
        "--help",
        "--bootstrap-help",
        dest="show_help",
        action="store_true",
        help="show this help message and exit",
    )
    bootstrap_options.add_argument(
        "--workspace",
        type=Path,
        metavar="PATH",
        help="use PATH as the workspace (default: directory containing luna.py)",
    )
    bootstrap_options.add_argument(
        "--offline",
        action="store_true",
        help="run bootstrap offline using the workspace and dependencies already installed",
    )
    bootstrap_options.add_argument(
        "--no-update-check",
        action="store_true",
        help="skip the repository update check even if forced",
    )
    bootstrap_options.add_argument(
        "--force-update-check",
        action="store_true",
        help="check for repository updates now, overriding the usual check interval",
    )
    bootstrap_options.add_argument(
        "--no-bootstrap-update",
        action="store_true",
        help="do not replace luna.py from the repository reference copy",
    )
    bootstrap_options.add_argument(
        "--bootstrap-only",
        action="store_true",
        help="prepare the workspace without starting the Luna manager",
    )
    bootstrap_options.add_argument(
        "--bootstrap-version",
        action="store_true",
        help="print bootstrap version information and exit",
    )
    bootstrap_options.add_argument(
        "--verbose-bootstrap",
        action="store_true",
        help="show commands and additional bootstrap diagnostics",
    )
    parser.add_argument(
        "manager_args",
        nargs=argparse.REMAINDER,
        metavar="COMMAND",
        help=argparse.SUPPRESS,
    )
    values = parser.parse_args(argv)
    manager_args = values.manager_args

    if values.show_help:
        if manager_args == ["commands"]:
            print(command_help())
        else:
            parser.print_help()
        return 0
    if values.bootstrap_version:
        print(f"Luna bootstrap {BOOTSTRAP_VERSION} (API {BOOTSTRAP_API})")
        return 0

    global VERBOSE
    VERBOSE = values.verbose_bootstrap
    return Options(
        workspace=canonical(values.workspace or script.parent),
        offline=values.offline,
        no_update_check=values.no_update_check,
        force_update_check=values.force_update_check,
        no_bootstrap_update=values.no_bootstrap_update,
        bootstrap_only=values.bootstrap_only,
        manager_args=tuple(manager_args),
    )


# ---------------------------------------------------------------------------
# Python and the private virtual environment
# ---------------------------------------------------------------------------


def ensure_python() -> None:
    if sys.version_info[:2] < MIN_PYTHON:
        raise fail(
            f"LunaRTOS requires Python {version_text(MIN_PYTHON)} or newer; "
            f"found Python {sys.version.split()[0]}."
        )


def venv_python(path: Path) -> Path:
    return path / "Scripts" / "python.exe" if os.name == "nt" else path / "bin" / "python"


def venv_bin(path: Path) -> Path:
    return path / ("Scripts" if os.name == "nt" else "bin")


def tool_environment(options: Options) -> dict[str, str]:
    environment = os.environ.copy()
    environment["VIRTUAL_ENV"] = str(options.venv)
    environment["PATH"] = str(venv_bin(options.venv)) + os.pathsep + environment.get("PATH", "")
    environment["PYTHONUTF8"] = "1"
    return environment


def enter_venv(options: Options, script: Path, original_args: Sequence[str]) -> None:
    if canonical(Path(sys.prefix)) == canonical(options.venv):
        return

    interpreter = venv_python(options.venv)
    if not interpreter.is_file():
        if options.venv.exists() and (
            not options.venv.is_dir() or any(options.venv.iterdir())
        ):
            raise fail(
                f"{options.venv} exists but is not a valid virtual environment. "
                "Rename or remove it and start Luna again."
            )
        info(f"Creating Python environment: {options.venv}")
        try:
            venv.EnvBuilder(
                with_pip=True,
                symlinks=os.name != "nt",
                prompt="LunaRTOS",
            ).create(options.venv)
        except Exception as error:
            raise fail(f"Could not create {options.venv}: {error}") from error

    if not interpreter.is_file():
        raise fail(f"Virtual-environment interpreter is missing: {interpreter}")

    environment = tool_environment(options)
    environment["LUNA_BOOTSTRAP_VENV_RESTARTED"] = "1"
    environment["LUNA_BOOTSTRAP_BANNER_SHOWN"] = "1"
    sys.stdout.flush()
    sys.stderr.flush()
    os.execve(
        str(interpreter),
        [str(interpreter), str(script), *original_args],
        environment,
    )


# ---------------------------------------------------------------------------
# Git, West and workspace setup
# ---------------------------------------------------------------------------


def ensure_git() -> str:
    git = shutil.which("git")
    if git is None:
        raise fail("Git was not found. Install Git and make it available in PATH.")
    result = run([git, "--version"], capture=True)
    version = numeric_version(result.stdout or result.stderr)
    if version < MIN_GIT:
        raise fail(
            f"Git {version_text(MIN_GIT)} or newer is required; "
            f"found {version_text(version)}."
        )
    debug(f"Using Git {version_text(version)}: {git}")
    return git


def ensure_west(options: Options) -> str:
    try:
        installed = importlib.metadata.version("west")
    except importlib.metadata.PackageNotFoundError:
        installed = None

    if installed is None or numeric_version(installed) < MIN_WEST:
        info("Installing West in the LunaRTOS Python environment ...")
        run(
            [
                sys.executable,
                "-m",
                "pip",
                "install",
                "--disable-pip-version-check",
                WEST_REQUIREMENT,
            ],
            cwd=options.workspace,
            env=tool_environment(options),
        )
        try:
            installed = importlib.metadata.version("west")
        except importlib.metadata.PackageNotFoundError as error:
            raise fail("West could not be installed.") from error

    if numeric_version(installed) < MIN_WEST:
        raise fail(f"West {version_text(MIN_WEST)} or newer is required.")
    debug(f"Using West {installed} from {sys.executable}")
    return installed


def git_run(
    git: str,
    args: Sequence[str | os.PathLike[str]],
    *,
    capture: bool = False,
    check: bool = True,
) -> subprocess.CompletedProcess[str]:
    return run([git, *args], capture=capture, check=check)


def west_run(
    options: Options,
    args: Sequence[str | os.PathLike[str]],
    *,
    capture: bool = False,
    check: bool = True,
) -> subprocess.CompletedProcess[str]:
    return run(
        [sys.executable, "-m", "west", *args],
        cwd=options.workspace,
        env=tool_environment(options),
        capture=capture,
        check=check,
    )


def is_git_repo(git: str, path: Path) -> bool:
    if not path.is_dir():
        return False
    result = git_run(
        git,
        ["-C", path, "rev-parse", "--is-inside-work-tree"],
        capture=True,
        check=False,
    )
    return result.returncode == 0 and result.stdout.strip() == "true"


def clone_repository(options: Options, git: str) -> None:
    if options.repository.exists():
        if is_git_repo(git, options.repository):
            return
        if options.repository.is_dir() and not any(options.repository.iterdir()):
            options.repository.rmdir()
        else:
            raise fail(f"Existing path is not a Git repository: {options.repository}")

    if options.offline:
        raise fail(f"LunaRTOS is missing at {options.repository}, but --offline was requested.")

    url = os.environ.get("LUNA_REPOSITORY_URL", REPOSITORY_URL)
    revision = os.environ.get("LUNA_REPOSITORY_REVISION")
    temporary = options.workspace / f".{REPOSITORY_DIR}.clone-{os.getpid()}"
    with contextlib.suppress(OSError):
        shutil.rmtree(temporary)

    info(f"Cloning LunaRTOS from {url} ...")
    arguments: list[str | os.PathLike[str]] = ["clone"]
    if revision:
        arguments += ["--branch", revision, "--single-branch"]
    arguments += [url, temporary]
    try:
        run([git, *arguments], cwd=options.workspace)
        os.replace(temporary, options.repository)
    except Exception:
        with contextlib.suppress(OSError):
            shutil.rmtree(temporary)
        raise


def validate_repository(options: Options, git: str) -> None:
    if not is_git_repo(git, options.repository):
        raise fail(f"Invalid LunaRTOS repository: {options.repository}")
    manifest = options.repository / MANIFEST_FILE
    if not manifest.is_file():
        raise fail(f"Expected West manifest is missing: {manifest}")


def ensure_workspace(options: Options) -> bool:
    if not (options.workspace / ".west").exists():
        info("Initializing West workspace ...")
        west_run(options, ["init", "-l", REPOSITORY_DIR])
        return True

    configured = west_run(
        options,
        ["config", "manifest.path"],
        capture=True,
        check=False,
    )
    if configured.returncode != 0:
        raise fail("The existing .west directory has no valid manifest.path setting.")
    configured_path = canonical(options.workspace / configured.stdout.strip())
    if configured_path != canonical(options.repository):
        raise fail(
            "The existing West workspace uses another manifest repository:\n"
            f"  configured: {configured_path}\n"
            f"  expected:   {options.repository}"
        )
    return False


def repository_revision(options: Options, git: str) -> str:
    return git_run(
        git,
        ["-C", options.repository, "rev-parse", "HEAD"],
        capture=True,
    ).stdout.strip()


def workspace_signature(options: Options, git: str) -> str:
    value = repository_revision(options, git) + sha256(options.repository / MANIFEST_FILE)
    return hashlib.sha256(value.encode("ascii")).hexdigest()


def workspace_incomplete(options: Options) -> bool:
    result = west_run(
        options,
        ["list", "-f", "{abspath}"],
        capture=True,
        check=False,
    )
    return result.returncode != 0 or any(
        not Path(line).exists() for line in result.stdout.splitlines() if line.strip()
    )


def ensure_west_projects(
    options: Options,
    git: str,
    state: dict[str, Any],
    newly_initialized: bool,
) -> bool:
    signature = workspace_signature(options, git)
    needed = (
        newly_initialized
        or state.get("workspace_signature") != signature
        or workspace_incomplete(options)
    )
    if not needed:
        return False
    if options.offline:
        raise fail("The West workspace needs an update, but --offline was requested.")

    info("Updating Zephyr and the LunaRTOS West dependencies ...")
    west_run(options, ["update"])
    state["workspace_signature"] = signature
    state["west_update_utc"] = utc_now().isoformat()
    return True


def install_python_requirements(
    options: Options,
    state: dict[str, Any],
    west_updated: bool,
) -> None:
    luna_requirements = options.repository / "scripts" / "luna" / "requirements.txt"
    if luna_requirements.is_file():
        signature = sha256(luna_requirements)
        if state.get("luna_requirements") != signature:
            if options.offline:
                raise fail("Luna Python requirements changed, but --offline was requested.")
            info("Installing LunaRTOS Python requirements ...")
            run(
                [
                    sys.executable,
                    "-m",
                    "pip",
                    "install",
                    "--quiet",
                    "--disable-pip-version-check",
                    "-r",
                    luna_requirements,
                ],
                cwd=options.repository,
                env=tool_environment(options),
            )
            state["luna_requirements"] = signature

    if not west_updated and state.get("zephyr_requirements_installed"):
        return
    if options.offline:
        raise fail("Zephyr Python requirements need installation, but --offline was requested.")

    info("Installing Zephyr Python requirements ...")
    west_run(options, ["packages", "pip", "--install"])
    state["zephyr_requirements_installed"] = True
    state["zephyr_requirements_utc"] = utc_now().isoformat()


# ---------------------------------------------------------------------------
# Periodic repository update check
# ---------------------------------------------------------------------------


def update_check_due(value: Any) -> bool:
    if not isinstance(value, str):
        return True
    try:
        previous = dt.datetime.fromisoformat(value)
    except ValueError:
        return True
    if previous.tzinfo is None:
        previous = previous.replace(tzinfo=dt.timezone.utc)
    return utc_now() - previous >= dt.timedelta(days=UPDATE_CHECK_DAYS)


def check_repository_update(options: Options, git: str, state: dict[str, Any]) -> None:
    if options.offline or options.no_update_check:
        return
    if not options.force_update_check and not update_check_due(state.get("remote_check_utc")):
        return

    state["remote_check_utc"] = utc_now().isoformat()
    info("Checking the LunaRTOS repository for updates ...")
    fetched = git_run(
        git,
        ["-C", options.repository, "fetch", "--quiet", "--prune", "origin"],
        capture=True,
        check=False,
    )
    if fetched.returncode != 0:
        warning((fetched.stderr or "Git fetch failed.").strip())
        return

    upstream = git_run(
        git,
        ["-C", options.repository, "rev-parse", "--abbrev-ref", "@{upstream}"],
        capture=True,
        check=False,
    )
    if upstream.returncode != 0 or not upstream.stdout.strip():
        warning("No upstream branch is configured; update comparison was skipped.")
        return

    branch = upstream.stdout.strip()
    comparison = git_run(
        git,
        ["-C", options.repository, "rev-list", "--left-right", "--count", f"HEAD...{branch}"],
        capture=True,
        check=False,
    )
    fields = comparison.stdout.split()
    if comparison.returncode != 0 or len(fields) != 2:
        warning("Could not compare the local LunaRTOS revision with its upstream.")
        return

    ahead, behind = (int(value) for value in fields)
    state["repository_ahead"] = ahead
    state["repository_behind"] = behind
    if behind and ahead:
        warning(
            f"The local LunaRTOS branch has diverged from {branch} "
            f"({ahead} local and {behind} remote commit(s))."
        )
    elif behind:
        info(
            f"A LunaRTOS update is available ({behind} commit(s) behind {branch}). "
            "Use the Luna update command to install it."
        )


# ---------------------------------------------------------------------------
# Bootstrap self-update
# ---------------------------------------------------------------------------


def bootstrap_metadata(path: Path) -> tuple[tuple[int, int, int], int] | None:
    try:
        text = path.read_text(encoding="utf-8")
    except OSError:
        return None
    version = re.search(
        r"^BOOTSTRAP_VERSION\s*=\s*['\"]([^'\"]+)['\"]\s*$",
        text,
        re.MULTILINE,
    )
    api = re.search(r"^BOOTSTRAP_API\s*=\s*(\d+)\s*$", text, re.MULTILINE)
    if version is None or api is None:
        return None
    return numeric_version(version.group(1)), int(api.group(1))


def replace_bootstrap(source: Path, target: Path) -> None:
    source_bytes = source.read_bytes()
    source_text = source_bytes.decode("utf-8")
    compile(source_text, str(source), "exec")
    descriptor, filename = tempfile.mkstemp(
        prefix=f".{target.name}.",
        suffix=".new",
        dir=target.parent,
    )
    temporary = Path(filename)
    try:
        with os.fdopen(descriptor, "wb") as output:
            output.write(source_bytes)
            output.flush()
            os.fsync(output.fileno())
        mode_source = target if target.exists() else source
        temporary.chmod(stat.S_IMODE(mode_source.stat().st_mode))
        os.replace(temporary, target)
    finally:
        with contextlib.suppress(OSError):
            temporary.unlink()


def update_bootstrap(options: Options, script: Path) -> bool:
    if options.no_bootstrap_update:
        return False
    reference = options.repository / "scripts" / "bootstrap" / "luna.py"
    if not reference.is_file() or canonical(reference) == canonical(script):
        return False
    try:
        if reference.read_bytes() == script.read_bytes():
            return False
    except OSError:
        return False

    metadata = bootstrap_metadata(reference)
    if metadata is None:
        warning(f"Ignoring bootstrap reference without valid metadata: {reference}")
        return False
    reference_version, reference_api = metadata
    if reference_version < numeric_version(BOOTSTRAP_VERSION):
        return False

    info(
        f"Updating bootstrapper {BOOTSTRAP_VERSION}/API {BOOTSTRAP_API} to "
        f"{version_text(reference_version)}/API {reference_api} ..."
    )
    try:
        replace_bootstrap(reference, script)
    except OSError as error:
        if reference_api > BOOTSTRAP_API:
            raise fail(
                "A newer bootstrap API is required, but luna.py could not be replaced: "
                f"{error}"
            ) from error
        warning(f"Could not replace luna.py: {error}")
        return False

    info("luna.py was updated. Run the same command again to continue.")
    return True


# ---------------------------------------------------------------------------
# Luna manager hand-off
# ---------------------------------------------------------------------------


def manager_command(repository: Path) -> list[str] | None:
    package = repository / "scripts" / "luna"
    if (
        (repository / "scripts" / "__init__.py").is_file()
        and (package / "__init__.py").is_file()
        and (package / "__main__.py").is_file()
    ):
        return [sys.executable, "-m", "scripts.luna"]
    return None


def start_manager(options: Options, script: Path) -> int:
    command = manager_command(options.repository)
    if command is None:
        raise fail(
            "The workspace is ready, but the Luna manager is missing. Expected "
            "scripts/luna/__main__.py as a Python package."
        )

    environment = tool_environment(options)
    environment.update(
        {
            "LUNA_BOOTSTRAPPED": "1",
            "LUNA_WORKSPACE": str(options.workspace),
            "LUNA_REPOSITORY": str(options.repository),
            "LUNA_BOOTSTRAP_FILE": str(script),
            "LUNA_BOOTSTRAP_VERSION": BOOTSTRAP_VERSION,
            "LUNA_BOOTSTRAP_API": str(BOOTSTRAP_API),
            "LUNA_VENV": str(options.venv),
            "LUNA_STATE_FILE": str(options.state_file),
            "LUNA_CONFIG_FILE": str(options.config_file),
        }
    )
    if options.offline:
        environment["LUNA_OFFLINE"] = "1"

    result = subprocess.run(
        [*command, *options.manager_args],
        cwd=options.repository,
        env=environment,
        check=False,
    )
    return result.returncode


# ---------------------------------------------------------------------------
# Main flow
# ---------------------------------------------------------------------------


def bootstrap(options: Options, script: Path, original_args: Sequence[str]) -> int:
    ensure_python()
    options.workspace.mkdir(parents=True, exist_ok=True)
    enter_venv(options, script, original_args)

    state = load_state(options.state_file)
    git = ensure_git()
    west = ensure_west(options)
    clone_repository(options, git)
    validate_repository(options, git)
    ensure_config_file(options)

    # A newly cloned or externally updated repository may require a newer
    # bootstrap contract. Restart before the old code changes the workspace.
    if update_bootstrap(options, script):
        return RESTART_REQUIRED

    new_workspace = ensure_workspace(options)
    west_updated = ensure_west_projects(options, git, state, new_workspace)
    install_python_requirements(options, state, west_updated)
    check_repository_update(options, git, state)

    state.update(
        {
            "python_version": sys.version.split()[0],
            "west_version": west,
            "repository_revision": repository_revision(options, git),
            "bootstrap_version": BOOTSTRAP_VERSION,
            "bootstrap_api": BOOTSTRAP_API,
            "last_successful_bootstrap_utc": utc_now().isoformat(),
        }
    )
    save_state(options.state_file, state)

    if options.bootstrap_only:
        info("LunaRTOS workspace bootstrap completed successfully.")
        return 0
    return start_manager(options, script)


def main(argv: Sequence[str] | None = None) -> int:
    original_args = tuple(sys.argv[1:] if argv is None else argv)
    script = canonical(Path(__file__))
    print_banner()
    try:
        options = parse_options(original_args, script)
        if isinstance(options, int):
            return options
        return bootstrap(options, script, original_args)
    except KeyboardInterrupt:
        print("\n[Luna:error] Interrupted by user.", file=sys.stderr)
        return 130
    except BootstrapError as error:
        print(f"[Luna:error] {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
