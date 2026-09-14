"""Read-only, bounded-memory HTTP sampling alongside the Luna monitor browser.

SPDX-FileCopyrightText: 2026 SkoBoTec UG
SPDX-License-Identifier: Apache-2.0
"""
from __future__ import annotations

import argparse
import json
import math
import time
import urllib.error
import urllib.request


def fetch(base: str, path: str, timeout: float) -> dict:
    with urllib.request.urlopen(base.rstrip("/") + path, timeout=timeout) as response:
        raw = response.read(1024 * 1024 + 1)
    if len(raw) > 1024 * 1024:
        raise ValueError("API response exceeds 1 MiB")
    result = json.loads(raw)
    if not isinstance(result, dict) or result.get("api_version") != 1:
        raise ValueError("unsupported API response")
    return result


def counter_deltas(previous: dict | None, current: dict) -> dict:
    """Only same-generation, newly published cumulative health counters."""
    if previous is None or any(previous[k] != current[k] for k in ("bridge_id", "generation")):
        return {}
    names = ("missed_ticks", "budget_overruns", "uart_rx_overruns", "dropped_fast_run",
             "phase_budget_overruns", "reserve_uses", "extended_main_cycles",
             "dropped_main_frames", "third_main_frame_tasks", "fourth_main_frame_tasks")
    old = previous["data"].get("health") or {}
    new = current["data"].get("health") or {}
    return {key: new[key] - old[key] if new[key] >= old[key] else None
            for key in names if key in old and key in new and new[key] != old[key]}


def run(base: str, duration: float, interval: float, timeout: float) -> int:
    """NDJSON to stdout; no UART, POST, automatic retries or implicit files."""
    if any(not math.isfinite(x) or x <= 0 for x in (duration, interval, timeout)):
        raise ValueError("duration, interval and timeout must be finite and positive")
    started = time.monotonic()
    samples = errors = unavailable = event_loss = generation_changes = 0
    previous = None
    bridge_id = None
    cursor = 0
    totals: dict[str, int] = {}
    interrupted = False
    try:
        while time.monotonic() - started < duration:
            tick = time.monotonic()
            try:
                sample = fetch(base, "/api/v1/diagnostics", timeout)
                if sample["bridge_id"] != bridge_id:
                    bridge_id = sample["bridge_id"]
                    cursor = sample["event_cursor"]  # start at attachment, not historical events
                if previous is not None and any(previous[k] != sample[k]
                                               for k in ("bridge_id", "generation")):
                    generation_changes += 1
                delta = counter_deltas(previous, sample)
                for key, value in delta.items():
                    if value is not None:
                        totals[key] = totals.get(key, 0) + value
                samples += 1
                unavailable += sample["connection"]["state"] != "online"
                print(json.dumps({"type": "sample", "snapshot": sample,
                                  "health_counter_deltas": delta}, allow_nan=False), flush=True)
                previous = sample
                # One bounded page per iteration. A lagging client sees explicit loss.
                events = fetch(base, f"/api/v1/events?after={cursor}&limit=200", timeout)
                if events["bridge_id"] == bridge_id:
                    cursor = events["data"]["next"]
                    event_loss += events["data"]["lost"]
                    print(json.dumps({"type": "events", **events}, allow_nan=False), flush=True)
            except (OSError, ValueError, KeyError, TypeError) as error:
                errors += 1
                print(json.dumps({"type": "http_error", "message": str(error)}), flush=True)
            remaining = min(interval - (time.monotonic() - tick),
                            duration - (time.monotonic() - started))
            if remaining > 0:
                time.sleep(remaining)
    except KeyboardInterrupt:
        interrupted = True
    print(json.dumps({"type": "summary", "elapsed_s": time.monotonic() - started,
                      "samples": samples, "http_errors": errors,
                      "unavailable_samples": unavailable, "event_records_lost": event_loss,
                      "generation_changes": generation_changes,
                      "observed_health_counter_increments": totals,
                      "interrupted": interrupted}), flush=True)
    return 130 if interrupted else (1 if errors or unavailable or event_loss or not samples else 0)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", default="http://127.0.0.1:8080")
    parser.add_argument("--duration", type=float, default=600)
    parser.add_argument("--interval", type=float, default=1)
    parser.add_argument("--timeout", type=float, default=2)
    args = parser.parse_args()
    try:
        return run(args.url, args.duration, args.interval, args.timeout)
    except ValueError as error:
        parser.error(str(error))


if __name__ == "__main__":
    raise SystemExit(main())
