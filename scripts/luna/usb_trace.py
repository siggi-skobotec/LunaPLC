"""Read USB diagnostic markers once through the dedicated application SMP port.

No reset, recovery, update preparation or firmware write is performed.
"""
# SPDX-License-Identifier: Apache-2.0
import argparse
import json
from datetime import datetime, timezone
from .firmware_update import GROUP, SmpClient


def capture(client):
    identity = client.identify()
    pages = [client.request(GROUP, 3, {"ep": 18, "offset": offset})
             for offset in range(0, 64, 8)]
    # Live pages are intentionally not an atomic snapshot: SMP itself creates events.
    stable = all(page.get("frozen") and
                 page.get("event_count") == pages[0].get("event_count")
                 for page in pages)
    return {"captured_utc": datetime.now(timezone.utc).isoformat(),
            "identity": identity, "frozen_history_consistent": stable,
            "debug_in_pages": pages,
            "event_fields": ["sequence", "uptime_ms", "kind", "endpoint_or_type", "value"],
            "event_kinds": {1: "enqueue", 2: "completion", 3: "enqueue_error",
                            4: "controller_event", 5: "debug_in_pending_5s",
                            6: "completion_delivery_error", 7: "sampled_error_register"},
            "hardware_fields": ["uptime_ms", "ISTAT", "ERRSTAT", "CTL", "STAT",
                                "ENDPT2", "BDT_EP2_IN_even", "BDT_EP2_IN_odd"]}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="dedicated SMP/update port, NOT the debug port")
    args = parser.parse_args(argv)
    client = SmpClient(args.port)
    try:
        print(json.dumps(capture(client), indent=2))
    finally:
        client.close()


if __name__ == "__main__":
    main()
