"""Summarize monitor_http_test NDJSON without reopening UART.
SPDX-License-Identifier: Apache-2.0
"""
import argparse
import collections
import json


def report(path):
    latest = None
    counts = collections.Counter()
    first = {}
    last = {}
    first_seven_uptime = None
    summaries = []
    errors = 0
    samples = 0
    epochs = set()
    for line in path:
        try:
            row = json.loads(line)
        except json.JSONDecodeError:  # live file may have a partial last record
            continue
        if row.get("type") == "http_error":
            errors += 1
        if row.get("type") == "summary":
            summaries.append(row)
        if row.get("type") != "sample":
            continue
        latest = row["snapshot"]
        samples += 1
        epoch = (latest["bridge_id"], latest["generation"])
        epochs.add(epoch)
        active = []
        for port, sensor in latest["data"]["sensors"].items():
            meta = latest["records"].get(f"sensors/{port}", {})
            if not meta.get("stale", True) and sensor["can_communication"]:
                active.append(port)
            key = (*epoch, port)
            first.setdefault(key, sensor["accepted_can_frames"])
            last[key] = sensor["accepted_can_frames"]
        counts[len(active)] += 1
        if len(active) >= 7 and first_seven_uptime is None:
            first_seven_uptime = (latest["data"].get("heartbeat") or {}).get("uptime_ms")
    if latest is None:
        return {"samples": 0, "http_errors": errors}
    epoch = (latest["bridge_id"], latest["generation"])
    sensors = {}
    for port, sensor in latest["data"]["sensors"].items():
        sensors[port] = {key: sensor.get(key) for key in
                        ("powered", "can_communication", "can_age_ms", "nox_expected", "nox_missing", "status")}
        sensors[port]["accepted_frame_growth"] = last[(*epoch, port)] - first[(*epoch, port)]
        sensors[port]["snapshot_age_ms"] = latest["records"][f"sensors/{port}"]["age_ms"]
    return {"samples": samples, "http_errors": errors, "epochs": len(epochs),
            "active_sensor_sample_histogram": dict(counts), "first_seven_uptime_ms": first_seven_uptime,
            "connection": latest["connection"], "identity": latest["data"].get("identity"),
            "heartbeat": latest["data"].get("heartbeat"), "health": latest["data"].get("health"),
            "sensors": sensors, "can_buses": latest["data"]["can_buses"],
            "collection_summaries": summaries}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=argparse.FileType("r"))
    args = parser.parse_args()
    with args.input:
        print(json.dumps(report(args.input), indent=2))
