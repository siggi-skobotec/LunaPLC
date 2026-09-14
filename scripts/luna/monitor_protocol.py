"""Luna Monitor wire framing shared by host-side tools."""

from __future__ import annotations

import dataclasses
import struct

MAGIC = b"\xA5\x5A"
MAX_PAYLOAD = 512

def decode_can_recovery(payload: bytes) -> dict:
    """Optional E31B extension; shared by HTTP and direct-UART tooling."""
    if len(payload) == 20:
        return {}
    if len(payload) != 56:
        raise ValueError("CAN record length")
    item = {"tx_pending": bool(payload[20]), "recovery_state": payload[21],
            "recovery_tx_counter": payload[22], "recovery_rx_counter": payload[23]}
    for name, offset in (("pending_age_ms", 24), ("maximum_pending_ms", 28),
                         ("recovery_count", 32), ("recovery_errors", 36),
                         ("ack_errors", 40), ("recovery_max_us", 48)):
        item[name] = struct.unpack_from("<I", payload, offset)[0]
    item["last_tx_error"] = struct.unpack_from("<i", payload, 44)[0]
    item["last_recovery_error"] = struct.unpack_from("<i", payload, 52)[0]
    return item

def decode_pit(payload: bytes, offset: int = 132) -> dict:
    count, gaps, gap, maximum, overruns, tenth, hz = struct.unpack_from("<7I", payload, offset)
    return {"pit_count": count, "pit_service_gaps": gaps,
            "pit_max_gap_us": gap * 1e6 / hz if hz else None,
            "pit_max_us": maximum * 1e6 / hz if hz else None,
            "pit_overruns": overruns,
            "pit_max_tenth_us": tenth * 1e6 / hz if hz else None}

def decode_panic(payload: bytes) -> dict:
    """Panic V1 is accepted without identity handshake or service registration."""
    if len(payload) < 180 or struct.unpack_from("<I", payload)[0] != 1:
        raise ValueError("unsupported panic record")
    names = ("version transport registers_valid reason luna_code param1 param2 uptime_lo uptime_hi "
             "exception pc lr xpsr r0 r1 r2 r3 r12 cfsr hfsr bfar mmfar "
             "pit_count pit_service_gaps pit_max_gap_cycles pit_max_cycles pit_overruns "
             "pit_max_tenth_cycles frequency scheduler_valid dropped_fast_run dropped_main_frames "
             "extended_main_cycles third_main_frame_tasks fourth_main_frame_tasks "
             "last_callback last_task").split()
    result = dict(zip(names, struct.unpack_from("<37I", payload)))
    result["uptime_ms"] = result.pop("uptime_lo") | (result.pop("uptime_hi") << 32)
    for name in ("param1", "param2"):
        if result[name] >= 2**31: result[name] -= 2**32
    result["build"] = payload[148:180].split(b"\0", 1)[0].decode("ascii", "replace")
    if len(payload) > 180:
        position = 180
        def words(count):
            nonlocal position
            if position + count * 4 > len(payload): raise ValueError("truncated panic extension")
            values = struct.unpack_from(f"<{count}I", payload, position)
            position += count * 4
            return values
        result["source_pc"], uart_count = words(2)
        if uart_count > 16: raise ValueError("panic UART count")
        result["uarts"] = [dict(zip(("instance", "rx_overruns", "hardware_errors"), words(3))) for _ in range(uart_count)]
        result["can_valid_mask"], = words(1)
        result["can"] = [dict(zip(("received_frames", "receive_drops", "transmitted_drw_frames", "transmit_errors"), words(4))) for _ in range(4)]
        irq_count, = words(1)
        if irq_count > 4: raise ValueError("panic IRQ count")
        result["irqs"] = [dict(zip(("vector", "count", "maximum_cycles"), words(3))) for _ in range(irq_count)]
        if position != len(payload): raise ValueError("panic extension length")
    return result


@dataclasses.dataclass(frozen=True, slots=True)
class Frame:
    process: int
    sub_id: int
    sequence: int
    payload: bytes


def crc16(data: bytes) -> int:
    value = 0xFFFF
    for byte in data:
        value ^= byte << 8
        for _ in range(8):
            value = ((value << 1) ^ 0x1021) & 0xFFFF if value & 0x8000 else (value << 1) & 0xFFFF
    return value


def encode(process: int, sub_id: int, sequence: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("monitor payload exceeds 512 bytes")
    body = struct.pack("<BBHH", process, sub_id, sequence, len(payload)) + payload
    return MAGIC + body + struct.pack("<H", crc16(body))


class Parser:
    """Bounded resynchronizing Luna Monitor stream parser."""

    def __init__(self) -> None:
        self.buffer = bytearray()
        self.crc_errors = 0
        self.oversize_frames = 0

    def feed(self, data: bytes) -> list[Frame]:
        self.buffer.extend(data)
        frames: list[Frame] = []
        while True:
            start = self.buffer.find(MAGIC)
            if start < 0:
                if self.buffer[-1:] != MAGIC[:1]:
                    self.buffer.clear()
                elif len(self.buffer) > 1:
                    del self.buffer[:-1]
                break
            if start:
                del self.buffer[:start]
            if len(self.buffer) < 8:
                break
            process, sub_id, sequence, length = struct.unpack_from("<BBHH", self.buffer, 2)
            if length > MAX_PAYLOAD:
                self.oversize_frames += 1
                del self.buffer[0]
                continue
            total = 10 + length
            if len(self.buffer) < total:
                break
            candidate = bytes(self.buffer[:total])
            expected = struct.unpack_from("<H", candidate, total - 2)[0]
            if crc16(candidate[2:-2]) != expected:
                self.crc_errors += 1
                del self.buffer[0]
                continue
            frames.append(Frame(process, sub_id, sequence, candidate[8:-2]))
            del self.buffer[:total]
        return frames
