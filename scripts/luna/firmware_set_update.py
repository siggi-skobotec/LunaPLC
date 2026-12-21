"""Luna SMP v2 component-set updates; transport errors require a manual retry.

The caller owns immutable bundle bytes and an explicit trusted public key.
Success requires a fresh boot session, durable joint acceptance and every active
component digest, not just a version string or an upload acknowledgement.
"""
# SPDX-License-Identifier: Apache-2.0
import hashlib
import json
import struct
import time
from .firmware_bundle import inspect_bundle, MAX_IMAGES
from .firmware_image import ImageError, compatibility
from .firmware_update import SmpClient, GROUP


def status(client):
    result = client.request(GROUP, 0)
    if (result.get("protocol") != 2 or type(result.get("count")) is not int or
            not 1 <= result["count"] <= MAX_IMAGES or
            not isinstance(result.get("serial"), str) or len(result["serial"]) != 32 or
            type(result.get("session")) is not int or not 0 < result["session"] <= 0xffffffff):
        raise ImageError("invalid_component_set_status")
    return result


def identify(client):
    result = status(client)
    components = []
    for index in range(result["count"]):
        item = client.request(GROUP, 3, {"image": index})
        if (item.get("image") != index or not isinstance(item.get("sha"), bytes) or
                len(item["sha"]) != 32 or not isinstance(item.get("cohort"), bytes) or
                len(item["cohort"]) != 32):
            raise ImageError("invalid_component_inventory")
        target = json.loads(item["identity"])
        target.update(version=[int(v) for v in item["version"].replace("+", ".").split(".")],
                      image_capacity=item["capacity"])
        components.append({"target": target, "sha256": item["sha"].hex(),
                           "cohort": item["cohort"].decode("ascii")})
    end = status(client)
    if (result["serial"], result["session"], result["count"], result["transaction"]) != (
            end["serial"], end["session"], end["count"], end["transaction"]):
        raise ImageError("target_changed_during_inventory")
    version = components[0]["target"]["version"]
    return {**end, "components": components, "target": components[0]["target"],
            "version": ".".join(map(str, version[:3])) + "+" + str(version[3])}


def check(bundle, current, expert=False):
    if current["count"] != len(bundle.images):
        return False, "component_count_mismatch"
    for image, component in zip(bundle.images, current["components"]):
        allowed, reason = compatibility(image, component["target"], expert=expert)
        if not allowed:
            return False, reason
    return True, "compatible"


def preview(port, data, public_key, expert=False):
    bundle = inspect_bundle(data, public_key)
    client = SmpClient(port)
    try:
        current = identify(client)
        allowed, reason = check(bundle, current, expert)
        return {"format": "luna-firmware-set", "current": current,
                "image": {"version": bundle.images[0].version, "metadata": bundle.images[0].metadata,
                          "sha256": hashlib.sha256(data).hexdigest(), "size": len(data)},
                "components": [{"version": image.version, "metadata": image.metadata,
                                "sha256": image.sha256, "size": image.size} for image in bundle.images],
                "cohort": bundle.cohort, "allowed": allowed, "reason": reason}
    finally:
        client.close()


def transfer(port, data, public_key, expected, *, expert=False,
             progress=lambda state, value: None, cancelled=lambda: False):
    bundle = inspect_bundle(data, public_key)
    if hashlib.sha256(data).hexdigest() != expected["image"]["sha256"]:
        raise ImageError("preview_image_changed")
    client = SmpClient(port)
    try:
        actual = identify(client)
        old = expected["current"]
        if any(actual[k] != old[k] for k in ("serial", "session", "count", "components", "transaction")):
            raise ImageError("preview_target_changed")
        allowed, reason = check(bundle, actual, expert)
        if not allowed:
            raise ImageError(reason)
        descriptors = b"".join(struct.pack("<I", image.size) + bytes.fromhex(image.sha256)
                               for image in bundle.images)
        client.request(GROUP, 1, {"serial": actual["serial"], "session": actual["session"],
                       "images": descriptors, "cohort": bundle.cohort.encode("ascii")}, write=True)
        progress("shutdown", 0)
        while True:
            if cancelled():
                raise RuntimeError("update_cancelled_reset_after_safe")
            state = status(client)
            if (state["serial"], state["session"]) != (actual["serial"], actual["session"]):
                raise ImageError("target_changed_during_shutdown")
            if state["failed"]:
                raise ImageError("target_update_failed")
            if state["state"] == 4:
                break
            time.sleep(0.25)
        total = sum(map(len, bundle.payloads)); sent = 0
        for index, payload in enumerate(bundle.payloads):
            for offset in range(0, len(payload), 512):
                if cancelled():
                    raise RuntimeError("update_cancelled_reset_after_safe")
                block = payload[offset:offset + 512]
                response = client.request(GROUP, 4, {"image": index, "off": offset, "data": block}, write=True)
                if (response.get("failed") or response.get("image") != index or
                        response.get("received") != offset + len(block)):
                    raise ImageError("component_upload_not_acknowledged")
                sent += len(block); progress("upload", sent / total)
        if cancelled():
            raise RuntimeError("update_cancelled_reset_after_safe")
        try:
            client.request(GROUP, 2, write=True)
        except (OSError, TimeoutError):
            # A lost acknowledgement cannot undo a durable commit. Never send
            # activation again; observe the actual post-reset component set.
            pass
        progress("restart", 1)
    finally:
        client.close()
    deadline = time.monotonic() + 90
    while time.monotonic() < deadline:
        if cancelled():
            raise RuntimeError("update_observation_cancelled")
        time.sleep(0.5)
        client = None
        try:
            client = SmpClient(port)
            booted = identify(client)
            if booted["serial"] != actual["serial"]:
                raise ImageError("post_reset_target_changed")
            if booted["session"] == actual["session"]:
                continue
            if booted["transaction"] == 6:
                if booted["components"] != actual["components"]:
                    raise ImageError("rollback_component_set_differs")
                raise ImageError("firmware_set_rolled_back_manual_retry_required")
            if booted["transaction"] != 4:
                continue
            if booted["count"] != len(bundle.images) or any(
                    component["sha256"] != image.sha256 or component["cohort"] != bundle.cohort
                    for component, image in zip(booted["components"], bundle.images)):
                if booted["components"] == actual["components"]:
                    raise ImageError("activation_not_observed_old_set_active_manual_retry_required")
                raise ImageError("accepted_firmware_set_differs")
            progress("success", 1)
            return booted
        except (OSError, TimeoutError):
            pass
        finally:
            if client:
                client.close()
    raise TimeoutError("firmware_set_not_jointly_confirmed")
