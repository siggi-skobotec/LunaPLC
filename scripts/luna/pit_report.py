#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Summarize UART qualification JSON; optionally symbolize binary panic PCs."""
import argparse
import collections
import json
import math
from pathlib import Path
import subprocess

def summarize(data):
    events = collections.Counter()
    for event in data.get("timing_events", []):
        if "delta" in event: events[event["counter"]] += event["delta"]
    minutes = data["actual_duration_s"] / 60
    return {
        "duration_s": data["actual_duration_s"],
        "observed_restarts": max(0, len(data.get("target_sessions", [])) - 1),
        "panics": data.get("panics", []),
        "timing_event_totals": dict(events),
        "timing_events_per_minute": {k: round(v / minutes, 3) for k, v in events.items()},
        "statistics": data.get("timing_statistics"),
        "last_health": data.get("last_health"),
        "can": data.get("can_buses"),
        "interrupts": data.get("interrupts"),
        "host_parser": {key: data.get("host_parser", {}).get(key)
                        for key in ("crc_errors", "oversize")},
        "sampled_cpu_percent": sample_distribution(data.get("health_samples", [])),
        "checks": data.get("checks"),
    }

def sample_distribution(samples):
    """Distribution of sampled short-window averages, not per-ISR WCET."""
    values = sorted(item["cpu_average_permille"] / 10 for item in samples)
    if not values: return None
    def quantile(fraction):
        return values[max(0, math.ceil(len(values) * fraction) - 1)]
    return {"samples": len(values), "minimum": values[0], "p50": quantile(.50),
            "p95": quantile(.95), "p99": quantile(.99), "maximum": values[-1]}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", nargs="+", type=Path)
    parser.add_argument("--elf", type=Path)
    parser.add_argument("--addr2line", default="arm-zephyr-eabi-addr2line")
    parser.add_argument("--output", type=Path, help="archive the summarized JSON")
    args = parser.parse_args()
    result = {}
    for path in args.reports:
        summary = summarize(json.loads(path.read_text()))
        for panic in summary["panics"]:
            if args.elf:
                if not panic["build"] or panic["build"].encode() not in args.elf.read_bytes():
                    raise SystemExit("Panic build identity does not match ELF")
                panic["symbols"] = {}
                for name in ("pc", "lr", "source_pc"):
                    address = panic.get(name, 0)
                    panic["symbols"][name] = subprocess.check_output(
                        [args.addr2line, "-e", str(args.elf), "-f", "-C", hex(address & ~1)],
                        text=True).strip() if address else "not captured"
        result[str(path)] = summary
    encoded = json.dumps(result, indent=2)
    if args.output:
        args.output.write_text(encoded + "\n", encoding="utf-8")
    print(encoded)

if __name__ == "__main__": main()
