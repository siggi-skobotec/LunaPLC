# SPDX-License-Identifier: Apache-2.0
import threading
import time
import unittest
from unittest.mock import patch

from scripts.luna.firmware_update_actor import FirmwareUpdateActor


class ActorTests(unittest.TestCase):
    def wait_state(self, actor, wanted):
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            state = actor.snapshot()
            if state['state'] == wanted and not actor.busy:
                return state
            time.sleep(.002)
        self.fail(actor.snapshot())

    def test_preview_is_bound_and_transfer_runs_on_actor(self):
        entered, release = threading.Event(), threading.Event()
        seen = []
        def preview(port, data, key, expert):
            entered.set()
            if not release.wait(2): raise TimeoutError('test release')
            seen.append((threading.get_ident(), port, data, key, expert))
            return {'allowed': True, 'image': {'sha256': 'bound'}}
        def transfer(port, data, key, expected, **kwargs):
            seen.append((threading.get_ident(), port, data, key, kwargs['expert']))
            self.assertEqual(expected['image']['sha256'], 'bound')
            kwargs['progress']('success', 1)
        with patch('scripts.luna.firmware_update_actor.preview', preview), \
             patch('scripts.luna.firmware_update_actor.transfer', transfer):
            actor = FirmwareUpdateActor('port', b'trusted')
            try:
                actor.stage(b'x'*64, expert=True)
                self.assertTrue(entered.wait(2))
                with self.assertRaises(RuntimeError): actor.stage(b'y'*64)
                release.set()
                state = self.wait_state(actor, 'preview')
                state['preview']['image']['sha256'] = 'tampered snapshot'
                with self.assertRaises(ValueError): actor.start('obsolete token')
                actor.start(state['token'])
                self.wait_state(actor, 'success')
                self.assertEqual(seen[0], seen[1])
                self.assertNotEqual(seen[0][0], threading.get_ident())
                self.assertIsNone(actor.data)
                with self.assertRaises(RuntimeError): actor.start(state['token'])
            finally:
                release.set()
                actor.stop()

    def test_rejected_preview_cannot_start(self):
        with patch('scripts.luna.firmware_update_actor.preview', return_value={'allowed': False}), \
             patch('scripts.luna.firmware_update_actor.transfer') as transfer:
            actor = FirmwareUpdateActor('port', b'trusted')
            try:
                actor.stage(b'x'*64)
                state = self.wait_state(actor, 'preview')
                with self.assertRaises(RuntimeError): actor.start(state['token'])
                transfer.assert_not_called()
            finally:
                actor.stop()

    def test_input_bounds_and_inspection_failure(self):
        with patch('scripts.luna.firmware_update_actor.preview', side_effect=ValueError('bad_signature')):
            actor = FirmwareUpdateActor('port', b'trusted')
            try:
                for invalid in (b'', bytes(2*1024*1024+1), bytearray(64)):
                    with self.assertRaises(ValueError): actor.stage(invalid)
                actor.stage(b'x'*64)
                state = self.wait_state(actor, 'error')
                self.assertEqual(state['error'], 'bad_signature')
                self.assertIsNone(actor.data)
                self.assertIsNone(state['token'])
            finally:
                actor.stop()


if __name__ == '__main__': unittest.main()
