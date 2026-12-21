"""Signed set identity and bounded archive parsing."""
# SPDX-License-Identifier: Apache-2.0
import io
import unittest
import uuid
import zipfile
import test_firmware_image as fixture
from scripts.luna.firmware_bundle import create_bundle, inspect_bundle, ImageError

class FirmwareBundleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        fixture.FirmwareImageTests.setUpClass()
        cls.factory = fixture.FirmwareImageTests()
        cls.pem = cls.factory.pem

    def image(self, *args, **kwargs):
        return self.factory.image(*args, **kwargs)
    def images(self, count, cohort="0123456789abcdef0123456789abcdef"):
        return tuple(self.image(dict(schema=1, hardware_id="board", mcu="mcu", core=f"C{i}",
            layout="layout", class_uuid=str(uuid.uuid5(uuid.NAMESPACE_OID, str(i))),
            application_id="project", project_name="Project"), cohort=cohort) for i in range(count))

    def test_generic_component_counts(self):
        for n in (1, 2, 3, 8):
            with self.subTest(n=n):
                payloads = self.images(n)
                bundle = inspect_bundle(create_bundle(payloads), self.pem)
                self.assertEqual(bundle.payloads, payloads)
                self.assertTrue(bundle.signature_verified)
                self.assertFalse(inspect_bundle(create_bundle(payloads)).signature_verified)

    def test_missing_mixed_and_duplicate_cohorts(self):
        with self.assertRaises(ImageError): create_bundle((self.image(),))
        with self.assertRaises(ImageError): create_bundle(self.images(9))
        first = self.images(2)
        with self.assertRaises(ImageError): create_bundle((first[0], first[0]))
        with self.assertRaises(ImageError):
            create_bundle((first[0], self.images(2, "f" * 32)[1]))

    def test_components_need_not_be_distinct_cores(self):
        payloads = self.images(2)
        bundle = inspect_bundle(create_bundle(payloads), self.pem)
        metadata = dict(bundle.images[1].metadata, core=bundle.images[0].metadata["core"])
        second = self.image(metadata, cohort=bundle.cohort)
        self.assertEqual(len(inspect_bundle(create_bundle((payloads[0], second)), self.pem).images), 2)

    def test_compression_rejected_without_duplicate_members(self):
        output = io.BytesIO()
        data = create_bundle(self.images(1))
        with zipfile.ZipFile(io.BytesIO(data)) as source, zipfile.ZipFile(output, "w") as dest:
            for member in source.infolist():
                dest.writestr(member.filename, source.read(member), compress_type=zipfile.ZIP_DEFLATED)
        with self.assertRaises(ImageError): inspect_bundle(output.getvalue(), self.pem)

    def test_archive_members_and_manifest_are_not_trusted(self):
        data = create_bundle(self.images(2))
        for name, payload, compression in (("../outside", b"x", zipfile.ZIP_STORED),
                ("manifest.json", b"{}", zipfile.ZIP_STORED),
                ("image-0.bin", self.images(2)[0], zipfile.ZIP_DEFLATED)):
            stream = io.BytesIO(data)
            with zipfile.ZipFile(stream, "a") as z:
                z.writestr(name, payload, compress_type=compression)
            with self.assertRaises(ImageError): inspect_bundle(stream.getvalue(), self.pem)

if __name__ == "__main__": unittest.main()
