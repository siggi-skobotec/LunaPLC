"""Thermocouple raw history, display statistics and MCU-owned laboratory zero (no dependencies)."""
# SPDX-License-Identifier: Apache-2.0
import math
import secrets
import struct
from ..monitor_i18n import ui_message
import time

APPLICATION_ID = 0x26000740
PROCESS_ID = 0x80
# Poll faster than the MCU's one-second sample cadence. A nominal 1 s host
# period plus serial-loop latency skips samples as the two clocks slip.
# accept() keys live records by MCU second, so repeated replies count once.
POLL_SECONDS = 0.5
# Display-only trend window; never authorizes or supplies EEPROM calibration.
OBSERVATION_SECONDS = 30
TAB = {"id": "l260007", "label": ui_message("thermocouple"), "page": "/projects/l260007.html"}
BASELINE, GAIN, CURVATURE = 274.0, 30.0, -0.1652 / 900
FIELDS = ("signal", "board", "a", "b", "aa", "bb", "ab", "ta", "tb")


def poll_request(index):
    return (0x80, 2, b""), index


def decode_record(payload):
    end, count, *values = struct.unpack("<II9d", payload)
    if count not in (0, 1, 10) or not all(math.isfinite(v) for v in values):
        raise ValueError("invalid thermocouple record")
    if count and (end < count or not 0 <= values[0] <= 2048 or not -100 <= values[1] <= 200):
        raise ValueError("invalid thermocouple measurement")
    if any(abs(v) > 1e9 for v in values) or values[4] < 0 or values[5] < 0:
        raise ValueError("invalid thermocouple moments")
    return dict(end=end, count=count, **dict(zip(FIELDS, values)))


def value(record, zero):
    d = zero - BASELINE
    return record["a"] + record["b"] * d + CURVATURE * d * d


def fit(records, zero):
    """Combine within-block moments and between-block means without resampling."""
    if not records:
        return {"complete": False, "stable": False, "seconds": 0,
                "mean_c": None, "drift_c": None, "noise_c": None}
    end = records[-1]["end"]
    selected = [r for r in records if r["end"] > end - OBSERVATION_SECONDS]
    n = sum(r["count"] for r in selected)
    start = selected[0]["end"] - selected[0]["count"]
    contiguous = all(a["end"] == b["end"] - b["count"] for a, b in zip(selected, selected[1:]))
    complete = contiguous and n >= OBSERVATION_SECONDS
    d = zero - BASELINE
    means = [(r, r["end"] - end - (r["count"] - 1) / 2, value(r, zero)) for r in selected]
    mt = sum(r["count"] * t for r, t, y in means) / n
    my = sum(r["count"] * y for r, t, y in means) / n
    tt = sum(r["count"] * ((r["count"] ** 2 - 1) / 12 + (t - mt) ** 2) for r, t, y in means)
    ty = sum(r["ta"] + d * r["tb"] + r["count"] * (t - mt) * (y - my) for r, t, y in means)
    yy = sum(r["aa"] + 2 * d * r["ab"] + d * d * r["bb"] + r["count"] * (y - my) ** 2 for r, t, y in means)
    slope = ty / tt if tt else 0
    return {"complete": complete, "stable": complete and abs(slope * OBSERVATION_SECONDS) < 0.5,
            "seconds": n, "start": start, "end": end, "mean_c": my,
            "drift_c": slope * OBSERVATION_SECONDS, "noise_c": math.sqrt(max(0, yy - slope * ty) / n),
            "slope_c_per_s": slope}


class Thermocouple:
    """Bridge-lock-owned bounded cache; all sessions use separate instances."""
    def __init__(self):
        self.live, self.history = {}, {}
        self.settings = None
        self.received = self.settings_received = 0.0
        self.previous_zero = None
        self.pending = None
        self.save_error = None
        self.cal = None
        self.cal_received = 0.0
        self.cal_pending = None
        self.lab = None
        self.lab_received = 0.0
        self.offset = None
        self.offset_received = 0.0
        self.offset_pending = None
        self.offset_message = None
        self.previous_offset = 0.0

    def prepare_offset(self, offset_k, online, host):
        if type(offset_k) not in (int, float) or not math.isfinite(offset_k) or not -20 <= offset_k <= 20:
            raise ValueError(ui_message("offset_range"))
        if not self.snapshot(online)["can_write_offset"]:
            raise RuntimeError(ui_message("offset_not_ready"))
        request = secrets.randbelow(2**32 - 1) + 1
        self.offset_pending = dict(request=request, host=host, started=time.monotonic())
        self.offset_message = "offset_pending"
        return struct.pack("<IIf", self.offset["revision"], request, offset_k)

    def prepare_zero(self, online):
        if not self.snapshot(online)["can_write_zero"]:
            raise RuntimeError(ui_message("enable_cal_and_wait_for_settling_and_fresh_firmware_confirmation"))
        request = secrets.randbelow(2**32 - 1) + 1
        self.pending = dict(request=request, started=time.monotonic())
        self.save_error = None
        return struct.pack("<III", self.settings["revision"], self.cal["request"], request)

    def prepare_cal(self, enabled, online):
        if type(enabled) is not bool:
            raise ValueError(ui_message("enabled_must_be_a_boolean"))
        if not online or self.cal is None or time.monotonic() - self.cal_received >= 3:
            raise RuntimeError(ui_message("fresh_cal_capable_firmware_required"))
        if self.cal_pending and time.monotonic() - self.cal_pending["started"] < 5:
            raise RuntimeError(ui_message("still_awaiting_cal_confirmation"))
        request = secrets.randbelow(2**32 - 1) + 1
        self.cal_pending = dict(request=request, started=time.monotonic())
        return struct.pack("<IB", request, enabled)

    def accept(self, sub, payload):
        if sub == 8:
            offset, revision, result, request, host = struct.unpack("<fIIII", payload)
            if not math.isfinite(offset) or not -20 <= offset <= 20 or result > 3:
                raise ValueError("invalid temperature offset state")
            if self.offset and revision != self.offset["revision"]:
                self.previous_zero = self.settings["zero_mv"] if self.settings else None
                self.previous_offset = self.offset["offset_k"]
            self.offset = dict(offset_k=offset, revision=revision, result=result, request=request, host=host)
            self.offset_received = time.monotonic()
            if self.offset_pending and self.offset_pending["request"] == request and self.offset_pending["host"] == host and result:
                self.offset_pending = None
                self.offset_message = {1:"offset_saved", 2:"offset_rejected", 3:"offset_failed"}[result]
        elif sub == 7:
            request, result, count, target, ready, mean = struct.unpack("<IIIIIf", payload)
            if result > 4 or target != 10 or count > target or ready > 1 or (not math.isnan(mean) and not 0 <= mean <= 2000):
                raise ValueError("invalid laboratory zero state")
            self.lab = dict(request=request, result=result, count=count, target=target,
                            ready=bool(ready), mean_mv=mean if math.isfinite(mean) else None)
            self.lab_received = time.monotonic()
            if self.pending and self.pending["request"] == request and result in (2, 3, 4):
                self.pending = None
        elif sub == 6:
            second, enabled, result, request, voltage = struct.unpack("<IIIIf", payload)
            if enabled > 1 or result > 3 or (not math.isnan(voltage) and not 0 <= voltage <= 2048):
                raise ValueError("invalid CAL state")
            if self.cal is None or self.cal["enabled"] != bool(enabled) or self.cal["request"] != request:
                self.live.clear()
            self.cal = dict(second=second, enabled=bool(enabled), result=result, request=request,
                            voltage_mv=voltage if math.isfinite(voltage) else None)
            self.cal_received = time.monotonic()
            if self.cal_pending and self.cal_pending["request"] == request:
                self.cal_pending = None
        elif sub in (1, 3):
            r = decode_record(payload)
            if sub == 1:
                self.received = time.monotonic() if r["count"] == 1 else 0
            if r["count"] == 0:
                return
            if r["count"] != (1 if sub == 1 else 10):
                raise ValueError("unexpected aggregate size")
            target = self.live if sub == 1 else self.history
            target[r["end"]] = r
            limit = 1800 if sub == 1 else 180
            while len(target) > limit:
                del target[min(target)]
        elif sub == 5:
            zero, revision, result, request, latest = struct.unpack("<fIIII", payload)
            if not math.isfinite(zero) or not 0 <= zero <= 2000 or result > 3:
                raise ValueError("invalid calibration state")
            if self.settings and revision != self.settings["revision"]:
                self.previous_zero = self.settings["zero_mv"]
                self.previous_offset = self.offset["offset_k"] if self.offset else 0.0
            self.settings = dict(zero_mv=zero, revision=revision, result=result, request=request, latest=latest)
            self.settings_received = time.monotonic()

    def records(self):
        if not self.live and not self.history:
            return []
        newest = max(max(self.live, default=0), max(self.history, default=0))
        rows = []
        for end in range(max(10, (newest - 1800) // 10 * 10), (newest // 10 + 1) * 10 + 1, 10):
            if end <= newest - 1800:
                continue
            seconds = [self.live.get(t) for t in range(end - 9, end + 1)]
            if all(seconds):
                rows.extend(seconds)
            elif end in self.history:
                rows.append(self.history[end])
            else:
                rows.extend(r for r in seconds if r)
        return rows

    def observation_records(self):
        """Trailing live seconds only: history never fills calibration gaps."""
        end = max(self.live, default=0)
        return [self.live[t] for t in sorted(self.live) if t > end - OBSERVATION_SECONDS]

    def snapshot(self, online):
        if self.offset_pending and time.monotonic() - self.offset_pending["started"] > 10:
            self.offset_pending = None
            self.offset_message = "offset_unconfirmed"
        offset_fresh = bool(online and self.offset and time.monotonic() - self.offset_received < 3)
        cal_timeout = bool(self.cal_pending and time.monotonic() - self.cal_pending["started"] >= 5)
        if cal_timeout:
            self.cal_pending = None
        if self.pending and time.monotonic() - self.pending["started"] > 20:
            self.pending = None
            self.save_error = ui_message("calibration_not_confirmed_check_device_status_no_automatic_retry")
        rows = self.records()
        live_rows = self.observation_records()
        fresh = (online and self.settings is not None and
                 time.monotonic() - self.received < 3 and time.monotonic() - self.settings_received < 3)
        stats = fit(live_rows, self.settings["zero_mv"]) if self.settings else fit([], BASELINE)
        stats["window_seconds"] = OBSERVATION_SECONDS
        fresh = fresh and bool(live_rows) and self.settings["latest"] == live_rows[-1]["end"]
        lab_fresh = online and self.lab is not None and time.monotonic() - self.lab_received < 3
        can_write = (lab_fresh and self.lab["ready"] and self.cal is not None and self.cal["enabled"]
                     and time.monotonic() - self.cal_received < 3 and self.settings is not None
                     and time.monotonic() - self.settings_received < 3
                     and not self.pending and not self.cal_pending)
        can_offset = bool(offset_fresh and lab_fresh and self.lab["result"] != 1 and
                          self.cal and not self.cal["enabled"] and self.cal["result"] < 2 and
                          time.monotonic() - self.cal_received < 3 and fresh and
                          not self.cal_pending and not self.pending and not self.offset_pending)
        offset_k = self.offset["offset_k"] if self.offset else 0.0
        stats["corrected_mean_c"] = stats["mean_c"] + offset_k if stats["mean_c"] is not None else None
        return {"offset": self.offset, "offset_k": offset_k, "offset_fresh": offset_fresh,
                "can_write_offset": can_offset, "offset_pending": self.offset_pending,
                "offset_message": self.offset_message, "previous_offset": self.previous_offset,
                "lab": self.lab, "lab_fresh": lab_fresh, "can_write_zero": bool(can_write), "records": rows, "settings": self.settings, "previous_zero": self.previous_zero,
                "live_record": self.live[max(self.live)] if self.live else None,
                "cal": self.cal, "cal_fresh": online and time.monotonic() - self.cal_received < 3,
                "cal_pending": self.cal_pending, "cal_timeout": cal_timeout,
                "fit": stats, "fresh": fresh, 
                "pending": self.pending, "save_error": self.save_error}
