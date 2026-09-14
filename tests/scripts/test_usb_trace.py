# SPDX-License-Identifier: Apache-2.0
import unittest
from scripts.luna.usb_trace import capture


class Client:
    def __init__(self, frozen=True, changing=False):
        self.calls = []
        self.frozen = frozen
        self.changing = changing

    def identify(self):
        return {"version": "0.1.1+15", "session": 123}

    def request(self, group, command, body):
        self.calls.append((group, command, body))
        return {"frozen": self.frozen,
                "event_count": 90 + (len(self.calls) if self.changing else 0)}


class TraceTests(unittest.TestCase):
    def test_read_only_pages(self):
        client = Client()
        result = capture(client)
        self.assertTrue(result["frozen_history_consistent"])
        self.assertEqual(client.calls, [(64, 3, {"ep": 18, "offset": n})
                                        for n in range(0, 64, 8)])
        self.assertEqual(result["identity"]["session"], 123)

    def test_live_is_not_atomic(self):
        self.assertFalse(capture(Client(frozen=False))["frozen_history_consistent"])

    def test_changed_snapshot_is_not_consistent(self):
        self.assertFalse(capture(Client(changing=True))["frozen_history_consistent"])


if __name__ == "__main__":
    unittest.main()
