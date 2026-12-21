"""Single bounded update actor; HTTP handlers never touch serial devices."""
# SPDX-License-Identifier: Apache-2.0
import copy
import queue
import secrets
import threading
from .firmware_update import preview, transfer
from .firmware_bundle import MAX_BUNDLE_BYTES


class FirmwareUpdateActor:
    def __init__(self, port, public_key):
        self.port, self.key = port, public_key
        self.lock = threading.Lock()
        self.jobs = queue.Queue(maxsize=1)
        self.stop_event = threading.Event()
        self.busy = False
        self.data = None
        self.expected = None
        self.expert = False
        self.state = {"state": "idle", "port": port, "progress": 0, "token": None}
        self.thread = threading.Thread(target=self._run, name="luna-update", daemon=True)
        self.thread.start()

    def snapshot(self):
        with self.lock:
            return copy.deepcopy(self.state)

    def stage(self, data, expert=False):
        limit = MAX_BUNDLE_BYTES if isinstance(data, bytes) and data.startswith(b"PK") else 2 * 1024 * 1024
        if not isinstance(data, bytes) or not 32 <= len(data) <= limit:
            raise ValueError("invalid_image_size")
        with self.lock:
            if self.busy:
                raise RuntimeError("update_busy")
            self.busy = True
            self.data, self.expected, self.expert = data, None, bool(expert)
            self.state = {"state": "inspect", "port": self.port, "progress": 0, "token": None}
            self.jobs.put_nowait("preview")

    def start(self, token):
        with self.lock:
            if self.busy or self.state["state"] != "preview" or not self.expected or not self.expected["allowed"]:
                raise RuntimeError("update_not_ready")
            if not isinstance(token, str) or not secrets.compare_digest(token, self.state["token"]):
                raise ValueError("preview_expired")
            self.busy = True
            self.state.update(state="starting", token=None)
            self.jobs.put_nowait("transfer")

    def _progress(self, state, value):
        with self.lock:
            self.state.update(state=state, progress=value)

    def _run(self):
        while not self.stop_event.is_set():
            try:
                job = self.jobs.get(timeout=0.25)
            except queue.Empty:
                continue
            try:
                if job == "preview":
                    result = preview(self.port, self.data, self.key, self.expert)
                    with self.lock:
                        self.expected = result
                        self.state.update(state="preview", preview=result, token=secrets.token_hex(16))
                else:
                    transfer(self.port, self.data, self.key, self.expected, expert=self.expert,
                             progress=self._progress, cancelled=self.stop_event.is_set)
            except Exception as error:
                with self.lock:
                    self.state.update(state="error", error=str(error), token=None)
            finally:
                with self.lock:
                    self.busy = False
                    if job == "transfer" or self.state["state"] == "error":
                        self.data = None
                        self.expected = None

    def stop(self):
        self.stop_event.set()
        self.thread.join(timeout=4)
