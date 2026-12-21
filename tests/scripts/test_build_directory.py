import io
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

from scripts.luna.commands import build_directory, flash_firmware
from scripts.luna.config import BuildSelection
from scripts.luna.terminal import Terminal


class BuildDirectoryTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.workspace = self.root / "current"
        self.repository = self.workspace / "luna-plc"
        self.directory = self.workspace / "build"
        self.zephyr = self.workspace / "zephyr"
        self.source = self.repository / "src" / "word-clock"
        self.board = "WordClock/mcxa346"
        self.directory.mkdir(parents=True)
        self._file(self.zephyr / "cmake" / "pristine.cmake")
        self._file(self.source / "CMakeLists.txt")
        self.target = SimpleNamespace(
            board=SimpleNamespace(identifier="WordClock"),
            processor=SimpleNamespace(identifier="MCXA346_0"),
            target_identifier="C0_M33F", build_directory=self.directory,
            source_directory=self.source, zephyr_board=self.board, sysbuild=False,
            board_root=self.repository / "src", sysbuild_image_file=None,
        )
        self.context = SimpleNamespace(
            workspace=self.workspace, repository=self.repository,
            config_file=self.workspace / ".luna" / "config.toml",
        )
        self._file(self.context.config_file)
        self.context.config_file.write_text("schema_version = 1\n", encoding="utf-8")
        self.stdout = io.StringIO()
        self.stderr = io.StringIO()
        self.enterContext(redirect_stdout(self.stdout))
        self.enterContext(redirect_stderr(self.stderr))

    def _file(self, path):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()

    def _cache(self, *, board=None, cached_directory=None, home=None):
        directory = cached_directory or self.directory
        values = {
            "CMAKE_CACHEFILE_DIR": directory,
            "APPLICATION_BINARY_DIR": directory,
            "CMAKE_HOME_DIRECTORY": home or self.source,
            "APPLICATION_SOURCE_DIR": self.source,
            "ZEPHYR_BASE": self.zephyr,
            "CACHED_BOARD": board or self.board,
        }
        (self.directory / "CMakeCache.txt").write_text(
            "".join(f"{key}:STRING={value}\n" for key, value in values.items()), encoding="utf-8",
        )

    def test_explicit_flash_archives_moved_cache_before_west(self):
        old_directory = self.root / "previous" / "build"
        old_artifact = old_directory / "previous.elf"
        self._file(old_artifact)
        self._cache(board="OtherBoard/mcxn947", cached_directory=old_directory)
        self._file(self.directory / ".old-ninja-log")
        calls = []

        def west(command, *args, **kwargs):
            calls.append(kwargs["action"])
            if kwargs["action"] == "Firmware preparation":
                self.assertFalse(self.directory.exists())
                self.directory.mkdir()
                self._cache()
            return 0

        with patch.object(flash_firmware.build_firmware, "resolve_build_target", return_value=self.target), \
             patch.object(flash_firmware, "_run_west", side_effect=west):
            self.assertEqual(flash_firmware.run(
                "WordClock", "MCXA346_0", "C0_M33F", None, self.context, Terminal(),
            ), 0)
        self.assertEqual(calls, ["Firmware preparation", "Firmware flash"])
        backup, = self.workspace.glob("build.luna-backup-*")
        self.assertTrue((backup / ".old-ninja-log").is_file())
        self.assertTrue(old_artifact.is_file())
        self.assertIn(str(old_directory), self.stderr.getvalue())

    def test_plain_flash_prompts_if_saved_target_differs_from_cache(self):
        self._cache(board="OtherBoard/mcxn947")
        issue = build_directory.inspect(self.directory, self.source, self.board, False, reuse_only=True)
        self.assertFalse(issue.automatic)
        self.assertIn("OtherBoard/mcxn947", issue.detail)

        saved = BuildSelection("WordClock", "MCXA346_0", "C0_M33F", self.board, "src/word-clock", "../build", False)
        with patch.object(flash_firmware.build_firmware, "resolve_build_target", return_value=self.target), \
             patch.object(flash_firmware, "_load_last_build", return_value=saved), \
             patch.object(flash_firmware, "_run_west") as west, \
             patch("sys.stdin.isatty", return_value=True), patch("builtins.input", return_value="") as prompt:
            self.assertEqual(flash_firmware.run(None, None, None, None, self.context, Terminal()), 2)
        prompt.assert_called_once()
        west.assert_not_called()
        self.assertTrue((self.directory / "CMakeCache.txt").is_file())

    def test_unknown_contents_can_only_be_archived_after_confirmation(self):
        evidence = self.directory / "notes.txt"
        evidence.write_text("keep this", encoding="utf-8")
        issue = build_directory.inspect(self.directory, self.source, self.board, False)

        with patch("sys.stdin.isatty", return_value=False), patch("builtins.input") as prompt:
            self.assertFalse(build_directory.repair(self.directory, issue))
        prompt.assert_not_called()
        self.assertTrue(evidence.exists())

        with patch("sys.stdin.isatty", return_value=True), patch("builtins.input", return_value="ja"):
            self.assertTrue(build_directory.repair(self.directory, issue))
        self.assertFalse(self.directory.exists())
        backup, = self.workspace.glob("build.luna-backup-*")
        self.assertEqual((backup / evidence.name).read_text(encoding="utf-8"), "keep this")

    def test_inconsistent_cmake_source_can_be_rebuilt(self):
        self._cache(home=self.repository / "outdated-app")
        issue = build_directory.inspect(self.directory, self.source, self.board, False)
        self.assertTrue(issue.automatic)
        self.assertIn("outdated-app", issue.detail)

    def test_current_cache_is_reusable(self):
        self._cache()
        self.assertIsNone(build_directory.inspect(self.directory, self.source, self.board, False, reuse_only=True))

    def test_workspace_lock_is_exclusive_and_can_be_reacquired(self):
        lock = self.workspace / ".luna" / "build.lock"
        with build_directory.workspace_build_lock(lock):
            with self.assertRaises(OSError), build_directory.workspace_build_lock(lock):
                self.fail("A second operation acquired the lock")
        with build_directory.workspace_build_lock(lock):
            self.assertTrue(lock.is_file())
