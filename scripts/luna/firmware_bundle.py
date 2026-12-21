"""Bounded Luna firmware sets, independent of the number of processor cores.

Only already signed images are packaged; no signing keys or device access.
The manifest is an index, never a trust anchor. Every image binds its role and
the common build cohort in signed, protected MCUboot TLVs.
"""
# SPDX-License-Identifier: Apache-2.0
from __future__ import annotations
from dataclasses import dataclass
import io
import json
import zipfile
from .firmware_image import FirmwareImage, ImageError, inspect_image, _unique_object

MAX_IMAGES = 8
MAX_IMAGE_BYTES = 2 * 1024 * 1024
MAX_BUNDLE_BYTES = MAX_IMAGES * MAX_IMAGE_BYTES + 8192


@dataclass(frozen=True)
class FirmwareBundle:
    cohort: str
    images: tuple[FirmwareImage, ...]
    payloads: tuple[bytes, ...]

    @property
    def signature_verified(self) -> bool:
        return all(image.signature_verified for image in self.images)


def _check_set(images: tuple[FirmwareImage, ...]) -> str:
    if not 1 <= len(images) <= MAX_IMAGES:
        raise ImageError("Firmware set requires 1..8 images")
    first = images[0]
    if first.cohort is None:
        raise ImageError("Firmware set requires signed full-build cohort")
    for image in images:
        if image.cohort != first.cohort or image.version != first.version:
            raise ImageError("Mixed firmware builds")
        for field in ("hardware_id", "mcu", "layout", "application_id"):
            if image.metadata[field] != first.metadata[field]:
                raise ImageError("Mixed firmware targets")
    if len({image.metadata["class_uuid"] for image in images}) != len(images):
        raise ImageError("Duplicate firmware component")
    return first.cohort


def create_bundle(payloads: tuple[bytes, ...], public_key_pem: bytes | None = None) -> bytes:
    """Package ordered image IDs 0..N-1. Does not authorize device activation."""
    if not 1 <= len(payloads) <= MAX_IMAGES:
        raise ImageError("Firmware set requires 1..8 images")
    images = tuple(inspect_image(data, public_key_pem) for data in payloads)
    cohort = _check_set(images)
    manifest = dict(format="luna-firmware-set", schema=1, cohort=cohort, images=[
        dict(id=i, file=f"image-{i}.bin", size=image.size, sha256=image.sha256)
        for i, image in enumerate(images)
    ])
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_STORED) as archive:
        archive.writestr("manifest.json", json.dumps(manifest, sort_keys=True, separators=(",", ":")))
        for i, data in enumerate(payloads):
            archive.writestr(f"image-{i}.bin", data)
    return output.getvalue()


def inspect_bundle(data: bytes, public_key_pem: bytes | None = None) -> FirmwareBundle:
    """Read-only inspection; activation requires trusted signature verification
    AND matching the complete ordered component inventory reported by the MCU.
    No extraction to disk. Compressed/encrypted/extra/duplicate members fail.
    """
    if not isinstance(data, bytes) or not 1 <= len(data) <= MAX_BUNDLE_BYTES:
        raise ImageError("Invalid firmware set size")
    try:
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            members = archive.infolist()
            if not 2 <= len(members) <= MAX_IMAGES + 1:
                raise ImageError("Invalid firmware set member count")
            names = [entry.filename for entry in members]
            if len(set(names)) != len(names) or "manifest.json" not in names:
                raise ImageError("Missing or duplicate firmware set member")
            for entry in members:
                limit = 4096 if entry.filename == "manifest.json" else MAX_IMAGE_BYTES
                if (entry.compress_type != zipfile.ZIP_STORED or entry.flag_bits & 1 or
                        not 0 < entry.file_size <= limit or entry.compress_size != entry.file_size):
                    raise ImageError("Unsupported firmware set member")
            manifest = json.loads(archive.read("manifest.json"), object_pairs_hook=_unique_object)
            if (not isinstance(manifest, dict) or
                    set(manifest) != {"format", "schema", "cohort", "images"} or
                    manifest["format"] != "luna-firmware-set" or
                    type(manifest["schema"]) is not int or manifest["schema"] != 1 or
                    not isinstance(manifest["images"], list) or
                    not 1 <= len(manifest["images"]) <= MAX_IMAGES):
                raise ImageError("Invalid firmware set manifest")
            entries = manifest["images"]
            if set(names) != {"manifest.json", *(f"image-{i}.bin" for i in range(len(entries)))}:
                raise ImageError("Unexpected firmware set members")
            payloads, images = [], []
            for i, entry in enumerate(entries):
                if (not isinstance(entry, dict) or set(entry) != {"id", "file", "size", "sha256"} or
                        type(entry["id"]) is not int or entry["id"] != i or
                        entry["file"] != f"image-{i}.bin" or type(entry["size"]) is not int):
                    raise ImageError("Invalid firmware component index")
                payload = archive.read(entry["file"])
                image = inspect_image(payload, public_key_pem)
                if image.size != entry["size"] or image.sha256 != entry["sha256"]:
                    raise ImageError("Firmware component digest/size mismatch")
                payloads.append(payload); images.append(image)
            cohort = _check_set(tuple(images))
            if manifest["cohort"] != cohort:
                raise ImageError("Manifest cohort differs from signed cohort")
            return FirmwareBundle(cohort, tuple(images), tuple(payloads))
    except (zipfile.BadZipFile, json.JSONDecodeError, UnicodeError, KeyError, TypeError, ValueError) as exc:
        raise ImageError(f"Invalid firmware set: {exc}") from exc
