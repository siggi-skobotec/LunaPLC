"""Signed export is read-only until verification succeeds; never overwrites."""
import tempfile
import unittest
from pathlib import Path
from scripts.luna.commands.export_update import export_image
from scripts.luna.cli import parse_arguments
from test_firmware_image import FirmwareImageTests


class ExportUpdateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        FirmwareImageTests.setUpClass()

    def test_export_and_no_overwrite(self):
        fixture = FirmwareImageTests()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, key, output = (root / n for n in ('source.bin', 'key.pem', 'export.bin'))
            source.write_bytes(fixture.image())
            key.write_bytes(fixture.pem)
            result = export_image(source, key, output)
            self.assertTrue(result.signature_verified)
            self.assertEqual(source.read_bytes(), output.read_bytes())
            with self.assertRaises(FileExistsError):
                export_image(source, key, output)
            self.assertEqual(source.read_bytes(), output.read_bytes())

    def test_invalid_input_creates_no_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, key, output = (root / n for n in ('source.bin', 'key.pem', 'export.bin'))
            source.write_bytes(b'not a firmware image')
            key.write_bytes(FirmwareImageTests.pem)
            with self.assertRaises(ValueError):
                export_image(source, key, output)
            self.assertFalse(output.exists())

    def test_parser(self):
        args = parse_arguments(['export-update', 'build/app.bin', '--output', 'delivery.bin'])
        self.assertEqual(args.image, 'build/app.bin')
        self.assertIsNone(args.public_key)
