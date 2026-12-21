"""Application-side Zephyr SMP updater. No bootloader transport or local signing.

One owner opens the explicitly selected update port. The caller supplies immutable
image bytes and a trusted target key; inspection precedes all device mutations.
Only the final, independently observed post-reset identity is success.
"""
# SPDX-License-Identifier: Apache-2.0
from __future__ import annotations
import base64
import binascii
import io
import json
import struct
import time
from pathlib import Path

import cbor2
from .firmware_image import inspect_image, compatibility, ImageError

GROUP = 64
MAX_PACKET = 1024


def serial_frames(packet: bytes) -> list[bytes]:
    if not 8 <= len(packet) <= MAX_PACKET:
        raise ValueError("invalid_smp_size")
    raw = struct.pack(">H", len(packet) + 2) + packet + struct.pack(">H", binascii.crc_hqx(packet, 0))
    return [(b"\x06\x09" if offset == 0 else b"\x04\x14") +
            base64.b64encode(raw[offset:offset + 60]) + b"\n"
            for offset in range(0, len(raw), 60)]


class SmpClient:
    def __init__(self, port: str, timeout: float = 3):
        import serial
        self.port = serial.Serial(port, 115200, timeout=0.1, write_timeout=timeout, exclusive=True)
        self.timeout = timeout
        self.sequence = 0
        self.port.reset_input_buffer()

    def close(self):
        self.port.close()

    def request(self, group: int, command: int, body=None, *, write=False):
        payload = cbor2.dumps({} if body is None else body)
        seq = self.sequence
        self.sequence = (seq + 1) & 255
        op = 2 if write else 0
        packet = struct.pack(">BBHHBB", op | 8, 0, len(payload), group, seq, command) + payload
        for frame in serial_frames(packet):
            if self.port.write(frame) != len(frame):
                raise OSError("short_smp_write")
        raw = bytearray()
        line_buffer = bytearray()
        length = None
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            line_buffer.extend(self.port.read_until(b"\n", 128 - len(line_buffer)))
            if len(line_buffer) >= 128:
                raise ValueError("oversize_smp_line")
            if not line_buffer.endswith(b"\n"):
                continue
            line = bytes(line_buffer)
            line_buffer.clear()
            if line[:2] == b"\x06\x09":
                raw.clear(); length = None
            elif line[:2] != b"\x04\x14" or length is None:
                continue
            try:
                raw.extend(base64.b64decode(line[2:-1], validate=True))
            except binascii.Error:
                raw.clear(); length = None
                continue
            if length is None and len(raw) >= 2:
                length = struct.unpack_from(">H", raw)[0]
                del raw[:2]
                if not 10 <= length <= MAX_PACKET + 2:
                    raise ValueError("invalid_smp_length")
            if len(raw) > MAX_PACKET + 2 or (length is not None and len(raw) > length):
                raise ValueError("oversize_smp_response")
            if length is None or len(raw) < length:
                continue
            if binascii.crc_hqx(raw, 0):
                raise ValueError("smp_crc_error")
            response = bytes(raw[:-2])
            rop, flags, size, rgroup, rseq, rid = struct.unpack_from(">BBHHBB", response)
            if (rop, flags, size, rgroup, rseq, rid) != (op + 1 | 8, 0, len(response)-8, group, seq, command):
                raise ValueError("smp_response_mismatch")
            stream = io.BytesIO(response[8:])
            result = cbor2.load(stream)
            if stream.read(1) or not isinstance(result, dict):
                raise ValueError("invalid_smp_payload")
            if result.get("rc", 0) or result.get("err"):
                raise RuntimeError(f"smp_error: {result}")
            return result
        raise TimeoutError("smp_response_timeout")

    def identify(self):
        result = self.request(GROUP, 0)
        if result.get("protocol") != 1 or not isinstance(result.get("serial"), str) or len(result["serial"]) != 32:
            raise ValueError("invalid_luna_update_identity")
        target = json.loads(result["identity"])
        parts = result["version"].replace("+", ".").split(".")
        target.update(version=[int(x) for x in parts], image_capacity=result["image_capacity"])
        if len(target["version"]) != 4:
            raise ValueError("invalid_luna_update_version")
        return {**result, "target": target}


def preview(port: str, data: bytes, public_key: bytes, expert=False):
    if data.startswith(b"PK"):
        from .firmware_set_update import preview as set_preview
        return set_preview(port, data, public_key, expert)
    image = inspect_image(data, public_key)
    client = SmpClient(port)
    try:
        current = client.identify()
        allowed, reason = compatibility(image, current["target"], expert=expert)
        return {"current": current, "image": {"version": image.version,
                "metadata": image.metadata, "sha256": image.sha256, "size": image.size},
                "allowed": allowed, "reason": reason}
    finally:
        client.close()


def transfer(port: str, data: bytes, public_key: bytes, expected: dict, *, expert=False,
             progress=lambda state, detail: None, cancelled=lambda: False):
    if data.startswith(b"PK"):
        from .firmware_set_update import transfer as set_transfer
        return set_transfer(port, data, public_key, expected, expert=expert,
                            progress=progress, cancelled=cancelled)
    image = inspect_image(data, public_key)
    if image.sha256 != expected["image"]["sha256"]:
        raise ImageError("preview_image_changed")
    client = SmpClient(port)
    try:
        actual = client.identify()
        if (actual["serial"], actual["session"], actual["target"]) != (
                expected["current"]["serial"], expected["current"]["session"], expected["current"]["target"]):
            raise ImageError("preview_target_changed")
        allowed, reason = compatibility(image, actual["target"], expert=expert)
        if not allowed:
            raise ImageError(reason)
        digest = bytes.fromhex(image.sha256)
        client.request(GROUP, 1, {"serial": actual["serial"], "session": actual["session"],
                       "size": len(data), "sha": digest}, write=True)
        progress("shutdown", 0)
        # A physical shutdown may take hours; no invented overall deadline.
        while True:
            if cancelled():
                raise RuntimeError("update_cancelled_reset_after_safe")
            state = client.identify()
            if (state["serial"], state["session"]) != (actual["serial"], actual["session"]):
                raise ImageError("target_changed_during_shutdown")
            if state["state"] == 4:
                break
            time.sleep(0.25)
        offset = 0
        while offset < len(data):
            if cancelled():
                raise RuntimeError("update_cancelled_reset_after_safe")
            body = {"image": 0, "off": offset, "data": data[offset:offset+256]}
            if offset == 0:
                body.update(len=len(data), sha=digest, upgrade=False)
            response = client.request(1, 1, body, write=True)
            next_offset = response.get("off")
            if type(next_offset) is not int or not offset < next_offset <= min(offset+256, len(data)):
                raise RuntimeError("unexpected_upload_offset")
            offset = next_offset
            progress("upload", offset / len(data))
        progress("verify", 1)
        # Application checks complete-file SHA and hardware class, MCUboot checks signature.
        client.request(GROUP, 2, {}, write=True)
        progress("restart", 1)
    finally:
        client.close()
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        time.sleep(0.5)
        client = None
        try:
            client = SmpClient(port)
            booted = client.identify()
            if booted["serial"] != actual["serial"]:
                raise ImageError("different_mcu_after_reset")
            if booted["session"] != actual["session"] and booted["target"]["version"] == list(image.version):
                # Read native image hash/state; equal versions alone cannot prove activation.
                images = client.request(1, 0).get("images", [])
                signed_end = struct.unpack_from("<H", data, 8)[0] + struct.unpack_from("<I", data, 12)[0] + struct.unpack_from("<H", data, 10)[0]
                import hashlib
                wanted = hashlib.sha256(data[:signed_end]).digest()
                if any(i.get("active") and i.get("confirmed") and i.get("hash") == wanted for i in images):
                    progress("success", 1)
                    return booted
        except (OSError, TimeoutError):
            pass
        finally:
            if client:
                client.close()
    raise TimeoutError("new_image_not_confirmed")


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="dedicated application SMP port (not debug UART)")
    parser.add_argument("image", type=Path)
    parser.add_argument("--public-key", type=Path, required=True)
    parser.add_argument("--expert", action="store_true")
    parser.add_argument("--apply", action="store_true", help="otherwise inspect only")
    args = parser.parse_args(argv)
    with args.image.open("rb") as source:
        from .firmware_bundle import MAX_BUNDLE_BYTES
        data = source.read(MAX_BUNDLE_BYTES + 1)
    key = args.public_key.read_bytes()
    result = preview(args.port, data, key, args.expert)
    print(json.dumps(result, indent=2))
    if args.apply:
        transfer(args.port, data, key, result, expert=args.expert,
                 progress=lambda state, value: print(state, value, flush=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
