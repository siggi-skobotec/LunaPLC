"""Bounded, read-only inspection of Luna MCUboot update images.

No ELF conversion, signing, device access or implicit key generation. Public
verification keys are supplied by trusted target configuration, never by the
uploaded image. This module is independent of HTTP and serial actors.
"""
# SPDX-License-Identifier: Apache-2.0
from __future__ import annotations

import hashlib
import json
import struct
import uuid
from dataclasses import dataclass


class ImageError(ValueError):
    pass


@dataclass(frozen=True)
class FirmwareImage:
    version: tuple[int, int, int, int]
    metadata: dict
    size: int
    sha256: str
    signature_verified: bool
    # Protected full-build cohort; absent on historical/core-only images.
    cohort: str | None = None


def _tlvs(data: bytes, start: int, magic: int) -> tuple[dict[int, bytes], int]:
    if start + 4 > len(data):
        raise ImageError("Truncated TLV header")
    actual, total = struct.unpack_from("<HH", data, start)
    end = start + total
    if actual != magic or total < 4 or end > len(data):
        raise ImageError("Invalid TLV area")
    entries = {}
    cursor = start + 4
    while cursor < end:
        if cursor + 4 > end:
            raise ImageError("Truncated TLV entry")
        tag, size = struct.unpack_from("<HH", data, cursor)
        cursor += 4
        if tag in entries or cursor + size > end:
            raise ImageError("Duplicate or truncated TLV")
        entries[tag] = data[cursor:cursor + size]
        cursor += size
    return entries, end


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ImageError("Duplicate metadata field")
        result[key] = value
    return result


def inspect_image(data: bytes, public_key_pem: bytes | None = None) -> FirmwareImage:
    """Inspect an unpadded signed .bin, at most 2 MiB; reject unknown formats.

    Without a trusted key, integrity is checked but signature_verified remains
    false. Such an inspection must never authorize a firmware update.
    Version is read from the signed MCUboot header, not a filename/manifest label.
    """
    if not isinstance(data, bytes) or not 32 <= len(data) <= 2 * 1024 * 1024:
        raise ImageError("Invalid image size")
    magic, load, header, protected, body, flags = struct.unpack_from("<IIHHII", data)
    if magic != 0x96F3B83D or header < 32 or not body or flags or load:
        raise ImageError("Unsupported image format (plain signed MCUboot BIN required)")
    start = header + body
    if start > len(data) or protected < 4:
        raise ImageError("Missing protected metadata")
    signed, signed_end = _tlvs(data, start, 0x6908)
    if signed_end != start + protected:
        raise ImageError("Protected size mismatch")
    unsigned, end = _tlvs(data, signed_end, 0x6907)
    if end != len(data):
        raise ImageError("Unexpected padding, trailer or combined factory image")
    # The current policy accepts only native CID + Luna metadata in protection,
    # and SHA256/RSA2048-PSS with key hash outside it. Fail closed on extensions.
    if set(signed) not in ({0x75, 0xA0}, {0x75, 0xA0, 0xA1}) or set(unsigned) != {0x01, 0x10, 0x20}:
        raise ImageError("Unsupported metadata or signature suite")
    cohort = None
    if 0xA1 in signed:
        if len(signed[0xA1]) != 32 or any(c not in b"0123456789abcdef" for c in signed[0xA1]):
            raise ImageError("Invalid firmware set cohort")
        cohort = signed[0xA1].decode("ascii")
    if len(signed[0x75]) != 16 or not 1 <= len(signed[0xA0]) <= 2048:
        raise ImageError("Invalid identity size")
    if len(unsigned[0x01]) != 32 or len(unsigned[0x10]) != 32 or len(unsigned[0x20]) != 256:
        raise ImageError("Invalid digest or signature length")
    digest = hashlib.sha256(data[:signed_end]).digest()
    if digest != unsigned[0x10]:
        raise ImageError("Image hash mismatch")
    verified = False
    if public_key_pem is not None:
        from cryptography.exceptions import InvalidSignature
        from cryptography.hazmat.primitives import hashes, serialization
        from cryptography.hazmat.primitives.asymmetric import padding, rsa
        try:
            key = serialization.load_pem_public_key(public_key_pem)
            if not isinstance(key, rsa.RSAPublicKey) or key.key_size != 2048:
                raise ImageError("RSA2048 verification key required")
            encoded = key.public_bytes(serialization.Encoding.DER, serialization.PublicFormat.PKCS1)
            if hashlib.sha256(encoded).digest() != unsigned[0x01]:
                raise ImageError("Signing key mismatch")
            key.verify(unsigned[0x20], data[:signed_end],
                       padding.PSS(mgf=padding.MGF1(hashes.SHA256()), salt_length=32),
                       hashes.SHA256())
        except (InvalidSignature, ValueError, TypeError) as exc:
            raise ImageError("Signature verification failed") from exc
        verified = True
    try:
        metadata = json.loads(signed[0xA0], object_pairs_hook=_unique_object)
        fields = {"hardware_id", "mcu", "core", "layout", "class_uuid",
                  "application_id", "project_name"}
        if not isinstance(metadata, dict) or set(metadata) != fields | {"schema"}:
            raise ImageError("Unknown identity schema")
        if type(metadata["schema"]) is not int or metadata["schema"] != 1:
            raise ImageError("Unknown identity schema version")
        for field in fields:
            value = metadata[field]
            if not isinstance(value, str) or not 1 <= len(value) <= 128 or any(ord(c) < 32 for c in value):
                raise ImageError("Invalid identity field")
        if uuid.UUID(metadata["class_uuid"]).bytes != signed[0x75]:
            raise ImageError("Conflicting hardware identities")
    except (ValueError, TypeError, KeyError, UnicodeError, RecursionError) as exc:
        raise ImageError("Invalid Luna metadata") from exc
    version = struct.unpack_from("<BBHI", data, 20)
    return FirmwareImage(version, metadata, len(data), hashlib.sha256(data).hexdigest(), verified, cohort)


def compatibility(image: FirmwareImage, target: dict, *, expert: bool = False) -> tuple[bool, str]:
    """Preflight only. Caller must bind fresh device identity/session and recheck
    at transfer time. Bootloader independently verifies hardware and signature.
    Slot capacity means usable signed-image capacity, excluding swap overhead.
    """
    if not image.signature_verified:
        return False, "signature_unverified"
    for field in ("hardware_id", "mcu", "core", "layout", "class_uuid"):
        if target.get(field) != image.metadata[field]:
            return False, "hardware_mismatch"
    capacity = target.get("image_capacity")
    if type(capacity) is not int or capacity <= 0 or image.size > capacity:
        return False, "image_too_large_or_capacity_unknown"
    project = target.get("application_id")
    current = target.get("version")
    if not isinstance(project, str) or not project:
        return False, "current_project_unknown"
    if not isinstance(current, (list, tuple)) or len(current) != 4 or any(type(v) is not int or v < 0 for v in current):
        return False, "current_version_unknown"
    if project != image.metadata["application_id"] and not expert:
        return False, "project_change_requires_expert"
    if image.version < tuple(current) and not expert:
        return False, "downgrade_requires_expert"
    return True, "compatible"
