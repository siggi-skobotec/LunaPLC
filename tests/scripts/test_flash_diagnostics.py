import io
import sys
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from types import SimpleNamespace

from scripts.luna.cli import parse_arguments
from scripts.luna.commands.flash_firmware import _run_west_flash_with_diagnostics, create_west_flash_command
from scripts.luna.config import BuildSelection


class FlashDiagnosticsTests(unittest.TestCase):
    def test_flash_requests_programmer_output_and_passes_runner(self):
        options = parse_arguments(["flash", "--runner", "linkserver", "L260010_V10", "MCXA346_0", "C0_M33F"])
        command = create_west_flash_command(Path("build"), runner=options.runner)
        self.assertEqual(command[1:], ["-m", "west", "-v", "flash", "-d", "build", "--runner", "linkserver"])

    def test_jlink_failure_keeps_programmer_message_and_explains_probe_choice(self):
        command = [sys.executable, "-c", (
            "import sys\n"
            "print('-- west flash: using runner jlink')\n"
            "print('Cannot connect to J-Link via USB.')\n"
            "print('FATAL ERROR: commander exited with status 1', file=sys.stderr)\n"
            "sys.exit(1)"
        )]
        selection = BuildSelection("L260010_V10", "MCXA346_0", "C0_M33F", "L260010_V10/mcxa346", "src", "build", False)
        stdout, stderr = io.StringIO(), io.StringIO()
        with redirect_stdout(stdout), redirect_stderr(stderr):
            result = _run_west_flash_with_diagnostics(command, SimpleNamespace(repository=Path.cwd()), selection)

        self.assertEqual(result, 1)
        self.assertIn("Cannot connect to J-Link via USB.", stdout.getvalue())
        self.assertIn("FATAL ERROR: commander exited with status 1", stdout.getvalue())
        self.assertIn("L260010_V10 / MCXA346_0 / C0_M33F using jlink", stderr.getvalue())
        self.assertIn("Check the USB connection and the probe type", stderr.getvalue())
        self.assertIn("flash --runner linkserver L260010_V10 MCXA346_0 C0_M33F", stderr.getvalue())
