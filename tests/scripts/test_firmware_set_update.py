"""SMP-v2 transaction boundaries and complete-set post-reset verification."""
# SPDX-License-Identifier: Apache-2.0
import json
import unittest
from unittest.mock import patch
import test_firmware_bundle as fixture
from scripts.luna import firmware_set_update as updater
from scripts.luna.firmware_bundle import create_bundle, inspect_bundle
from scripts.luna.firmware_image import ImageError


class FirmwareSetUpdateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        fixture.FirmwareBundleTests.setUpClass()
        cls.factory = fixture.FirmwareBundleTests()
        cls.key = cls.factory.pem

    def prepare(self, count=2):
        self.data = create_bundle(self.factory.images(count))
        self.bundle = inspect_bundle(self.data, self.key)
        self.activated = False
        self.prepared = False
        self.rollback = False
        self.corrupt_last = False
        self.drop_chunk = False
        self.drop_activation_ack = False
        self.serial = "1" * 32
        self.writes = []
        test = self

        class Client:
            def __init__(self, port): pass
            def close(self): pass
            def request(self, group, command, body=None, *, write=False):
                if write:
                    test.writes.append(command)
                    if command == 1: test.prepared = True
                    if command == 2:
                        test.activated = True
                        if test.drop_activation_ack: raise TimeoutError("lost commit acknowledgement")
                    if command == 4:
                        if test.drop_chunk: raise TimeoutError("cable")
                        return {"image": body["image"], "received": body["off"] + len(body["data"])}
                if command == 3:
                    index = body["image"]; image = test.bundle.images[index]
                    active = test.activated and not test.rollback
                    return {"image": index, "sha": bytes.fromhex(image.sha256) if active and
                            not (test.corrupt_last and index == count - 1) else bytes(32),
                            "cohort": test.bundle.cohort.encode() if active else b"0" * 32,
                            "identity": json.dumps(image.metadata), "version": "0.1.3+1", "capacity": 466944}
                return {"protocol": 2, "serial": test.serial, "session": 2 if test.activated else 1,
                        "count": count, "transaction": 6 if test.activated and test.rollback else 4,
                        "state": 4 if test.prepared else 1, "failed": 0}
        self.client = Client

    def run_transfer(self):
        with patch.object(updater, "SmpClient", self.client), patch.object(updater.time, "sleep"):
            preview = updater.preview("port", self.data, self.key, expert=True)
            return updater.transfer("port", self.data, self.key, preview, expert=True)

    def test_all_configured_components_are_verified(self):
        for count in (1, 2, 3, 8):
            self.prepare(count)
            self.assertEqual(self.run_transfer()["count"], count)
            self.assertEqual(self.writes.count(1), 1)
            self.assertEqual(self.writes.count(2), 1)

    def test_one_wrong_active_component_is_not_success(self):
        self.prepare(); self.corrupt_last = True
        with self.assertRaisesRegex(ImageError, "accepted_firmware_set_differs"):
            self.run_transfer()

    def test_rollback_requires_manual_retry(self):
        self.prepare(); self.rollback = True
        with self.assertRaisesRegex(ImageError, "manual_retry_required"):
            self.run_transfer()
        self.assertEqual(self.writes.count(1), 1)

    def test_transfer_error_never_activates_or_retries(self):
        self.prepare(); self.drop_chunk = True
        with self.assertRaises(TimeoutError): self.run_transfer()
        self.assertEqual(self.writes, [1, 4])

    def test_changed_target_is_rejected_before_prepare(self):
        self.prepare()
        with patch.object(updater, "SmpClient", self.client):
            preview = updater.preview("port", self.data, self.key, expert=True)
            self.serial = "2" * 32
            with self.assertRaisesRegex(ImageError, "preview_target_changed"):
                updater.transfer("port", self.data, self.key, preview, expert=True)
        self.assertEqual(self.writes, [])

    def test_lost_commit_ack_is_observed_without_reactivating(self):
        self.prepare(); self.drop_activation_ack = True
        self.assertEqual(self.run_transfer()["transaction"], 4)
        self.assertEqual(self.writes.count(2), 1)


if __name__ == "__main__": unittest.main()
