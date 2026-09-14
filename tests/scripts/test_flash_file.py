# SPDX-License-Identifier: Apache-2.0
import contextlib
import io
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
from scripts.luna.cli import parse_arguments
from scripts.luna.commands.flash_file import run, validate_hex
from scripts.luna.terminal import Terminal

HEX = b':0100000001FE\n:00000001FF\n'


class FlashFileTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.image = self.root / 'firmware with spaces.hex'
        self.image.write_bytes(HEX)
        self.context = SimpleNamespace(workspace=self.root)
        self.terminal = Terminal(force_color=False)

    def args(self, *extra):
        return parse_arguments(['flash-file', self.image.name, '--device', 'MCXA156',
                                '--linkserver', '/test/LinkServer', *extra])

    def invoke(self, args):
        with contextlib.redirect_stdout(io.StringIO()):
            return run(args, None, self.context, self.terminal)

    def test_dry_run_does_not_execute(self):
        with patch('scripts.luna.commands.flash_file.subprocess.run') as process:
            self.assertEqual(self.invoke(self.args('--dry-run')), 0)
            process.assert_not_called()

    def test_direct_command_and_exit_code(self):
        with patch('scripts.luna.commands.flash_file.subprocess.run',
                   return_value=SimpleNamespace(returncode=7)) as process:
            self.assertEqual(self.invoke(self.args('--probe', '#1')), 7)
            self.assertEqual(process.call_args.args[0], ['/test/LinkServer', 'flash',
                '--update-mode', 'none', '--probe', '#1', 'MCXA156', 'load', str(self.image)])
            self.assertNotIn('shell', process.call_args.kwargs)

    def test_absolute_path(self):
        args = self.args('--dry-run')
        args.image = str(self.image)
        self.assertEqual(self.invoke(args), 0)

    def test_invalid_hex_never_executes(self):
        for raw in (b'', b':0100000001FF\n:00000001FF\n', HEX + HEX,
                    b':0100000001FE\n', b':00000001FF\n', b'not hex'):
            with self.subTest(raw=raw):
                self.image.write_bytes(raw)
                with patch('scripts.luna.commands.flash_file.subprocess.run') as process:
                    self.assertEqual(self.invoke(self.args()), 2)
                    process.assert_not_called()

    def test_missing_file(self):
        self.image.unlink()
        self.assertEqual(self.invoke(self.args()), 2)

    def test_executable_error(self):
        with patch('scripts.luna.commands.flash_file.subprocess.run', side_effect=FileNotFoundError()):
            self.assertEqual(self.invoke(self.args()), 2)

    def test_device_required(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            parse_arguments(['flash-file', 'firmware.hex'])

    def test_entrypoint_skips_database_and_config(self):
        from scripts.luna.__main__ import main
        with patch('scripts.luna.__main__.RuntimeContext.from_environment', return_value=self.context), \
             patch('scripts.luna.__main__.BoardDatabase.load') as database, \
             patch('scripts.luna.__main__.load_config') as config, \
             contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(main(['flash-file', str(self.image), '--device', 'MCXA156',
                                   '--linkserver', '/test/LinkServer', '--dry-run']), 0)
            database.assert_not_called()
            config.assert_not_called()

    def test_success(self):
        with patch('scripts.luna.commands.flash_file.subprocess.run',
                   return_value=SimpleNamespace(returncode=0)):
            self.assertEqual(self.invoke(self.args()), 0)


if __name__ == '__main__':
    unittest.main()
