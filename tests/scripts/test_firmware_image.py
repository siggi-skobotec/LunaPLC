"""Read-only firmware preflight: malformed inputs never authorize an update."""
# SPDX-License-Identifier: Apache-2.0
import hashlib
import json
import struct
import unittest
import uuid
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa
from scripts.luna.firmware_image import ImageError, inspect_image, compatibility


class FirmwareImageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        cls.pem = cls.key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)

    def image(self, metadata=None, version=(0, 1, 1, 13), cohort=None):
        self.meta = metadata or dict(schema=1, hardware_id="board", mcu="mcu", core="core",
            layout="layout", class_uuid="4ea0123a-348c-5e1c-b24f-1fbac1f9e9a3",
            application_id="project", project_name="Project")
        def tlv(tag, value):
            return struct.pack('<HH', tag, len(value)) + value
        protected = tlv(0x75, uuid.UUID(self.meta['class_uuid']).bytes) + tlv(0xa0, json.dumps(self.meta).encode())
        if cohort is not None:
            protected += tlv(0xa1, cohort.encode())
        protected = struct.pack('<HH', 0x6908, len(protected) + 4) + protected
        raw = struct.pack('<IIHHIIBBHII', 0x96f3b83d, 0, 32, len(protected), 64, 0, *version, 0)
        raw += bytes(64) + protected
        signature = self.key.sign(raw, padding.PSS(mgf=padding.MGF1(hashes.SHA256()), salt_length=32), hashes.SHA256())
        der = self.key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.PKCS1)
        trailer = tlv(0x01, hashlib.sha256(der).digest()) + tlv(0x10, hashlib.sha256(raw).digest()) + tlv(0x20, signature)
        return raw + struct.pack('<HH', 0x6907, len(trailer) + 4) + trailer

    def test_verified_and_compatibility(self):
        image = inspect_image(self.image(), self.pem)
        self.assertTrue(image.signature_verified)
        self.assertEqual(image.version, (0, 1, 1, 13))
        target = dict(image.metadata, image_capacity=480000, version=[0, 1, 1, 12])
        self.assertEqual(compatibility(image, target), (True, 'compatible'))
        target['application_id'] = 'another'
        self.assertFalse(compatibility(image, target)[0])
        self.assertTrue(compatibility(image, target, expert=True)[0])
        target['mcu'] = 'different'
        self.assertFalse(compatibility(image, target, expert=True)[0])

    def test_downgrade_capacity_and_unknown(self):
        image = inspect_image(self.image(), self.pem)
        target = dict(image.metadata, image_capacity=480000, version=[0, 1, 1, 14])
        self.assertFalse(compatibility(image, target)[0])
        self.assertTrue(compatibility(image, target, expert=True)[0])
        target['image_capacity'] = 10
        self.assertFalse(compatibility(image, target, expert=True)[0])
        target['image_capacity'] = 480000
        target.pop('version')
        self.assertFalse(compatibility(image, target, expert=True)[0])

    def test_without_key_never_authorizes(self):
        image = inspect_image(self.image())
        self.assertFalse(image.signature_verified)
        self.assertFalse(compatibility(image, {}, expert=True)[0])

    def test_corruption_and_truncation(self):
        raw = self.image()
        for broken in [b'\x7fELF' + bytes(128), raw + b'\xff', raw[:20], raw[:-1],
                       raw[:40] + bytes([raw[40] ^ 1]) + raw[41:],
                       raw[:-1] + bytes([raw[-1] ^ 1])]:
            with self.subTest(length=len(broken)), self.assertRaises(ImageError):
                inspect_image(broken, self.pem)

    def test_wrong_key(self):
        other = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        pem = other.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
        with self.assertRaises(ImageError):
            inspect_image(self.image(), pem)

    def test_untrusted_metadata(self):
        self.image()
        for field, value in [('schema', True), ('hardware_id', []), ('project_name', 'bad\x00name')]:
            with self.subTest(field=field), self.assertRaises(ImageError):
                inspect_image(self.image(dict(self.meta, **{field: value})), self.pem)


if __name__ == '__main__':
    unittest.main()
