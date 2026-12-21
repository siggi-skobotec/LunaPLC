# Luna Monitor Python bridge

Status: canonical initial middleware design

The implemented Luna.py commands and additive diagnostic API are specified in
[Luna.py API reference](luna-py-api.md). That reference also identifies initial
design features not yet implemented, including browser-focus arbitration.

## 1. Responsibility

The Python bridge is the single owner of a local Luna monitor UART. It validates
the Luna Monitor envelope, sends bounded heartbeats/commands, converts
documented wire records into an in-memory model and exposes that model through
HTTP/JSON.

It is middleware, not the web application and not a PLC runtime. It does not
generate page markup, evaluate machine safety, invent missing sensor values or
store high-frequency history on disk.

## 2. Intended repository layout

```text
monitor/
├── backend/
│   ├── luna_monitor/
│   │   ├── protocol.py
│   │   ├── serial_connection.py
│   │   ├── discovery.py
│   │   ├── activity_scheduler.py
│   │   ├── state_store.py
│   │   ├── process_decoders/
│   │   └── http_api.py
│   └── main.py
├── web/
├── tests/
├── requirements.txt
└── README.md
```

Protocol encoding/decoding must be usable without importing the HTTP server.
Process decoders must be usable in tests without a serial device. Static web
assets must remain usable with any server implementing the same JSON contract.

## 3. Serial discovery and ownership

Configuration may select an explicit stable `/dev/serial/by-id/...` path. When
automatic discovery is enabled, the bridge:

1. enumerates stable by-id paths before volatile `ttyUSBn` names;
2. opens one candidate exclusively where the platform supports it;
3. avoids toggling DTR/RTS unless target configuration requires it;
4. listens for a valid `TARGET_HEARTBEAT` and reads its LunaPLC version;
5. selects only an explicitly supported codec for that LunaPLC version;
6. sends `MANIFEST_REQUEST` plus `HOST_HEARTBEAT` to prove bidirectional
   communication;
7. accepts the port only after CRC, `MANIFEST_SNAPSHOT` and expected application
   policy pass;
8. closes rejected candidates before trying another.

Seeing readable ASCII or receiving `TARGET_HEARTBEAT` alone is insufficient for
a fully usable connection. A manifest publication following the request
confirms the host-to-target direction. An unsupported LunaPLC version remains
passive and receives no command.

Only one bridge process may own a port. Browser processes, terminal programs
and secondary tools communicate through the bridge or explicitly stop it first.

## 4. Connection state machine

```text
DISCONNECTED
 -> PROBING
 -> VERSION_CHECK
 -> MANIFEST
 -> ONLINE
 -> STALE
 -> DISCONNECTED
```

The state model retains reason and timestamp for the last transition. Loss of
target heartbeats, a requested snapshot, serial removal, target session change
and parser error rate are distinct diagnostics.

Reconnect uses bounded backoff and does not spin. A new `session_id` clears
pending command observations, target-sequence comparisons and target state that
cannot safely cross a reboot. The last snapshot may remain visible as stale,
with explicit age and connection state.

## 5. Serial actor, host heartbeat and active view

Exactly one serial actor owns reads, writes, parser state, a per-open
`host_session_id`, host sequence and flow-control state. HTTP handlers never
call pyserial directly.

The bridge sends `HOST_HEARTBEAT` with the stable ID of the current serial-owner
session once per second and immediately when the frontend's active Process/View
changes. This is the demand signal for optional
target publications. Multiple browser clients are aggregated by the bridge;
they never multiply UART traffic directly.

The initial host heartbeat represents exactly one active detailed Process/View.
If several browsers show different pages, the bridge selects the most recently
focused visible compatible view; every browser continues reading cached state,
and non-selected detail is explicitly allowed to age. Supporting simultaneous
active Process IDs would require a later explicit payload revision rather than
silently treating the one-byte field as a bitmap.

The initial publication plan is:

```text
TARGET_HEARTBEAT:             target, always 1 Hz
HOST_HEARTBEAT:               bridge, 1 Hz and on view change
L260009 sensor snapshots:     target schedule while its view is active
runtime summary/details:      target schedule while Runtime is active
logs/system errors:           target events, independent of active view
explicit snapshot requests:   occasional recovery/diagnostic demand
```

The exact process publication rate is part of the matching LunaPLC codec, but
page refreshes do not increase it. A slow or absent target produces stale state
rather than an unbounded request queue.

Mutating commands are never retried automatically and receive no UART
acknowledgement. An HTTP command result includes target session and host
sequence and remains `pending observation` until a later authoritative
publication confirms the requested state or the observation deadline expires.

On `RX_PAUSE`, the actor stops new commands, requests and ordinary host
heartbeats while continuing to read target traffic. It resumes only after
`RX_RESUME`; the next host heartbeat is then sent immediately. Flow-control
records and overflow counters are visible diagnostics, not command
acknowledgements.

## 6. In-memory state ownership

The state store owns the latest decoded immutable-style snapshot per connected
target and process-specific key, such as a physical sensor port. Each record
includes:

- value and explicit validity;
- target generation/revision where provided;
- target uptime or source timestamp;
- bridge receive monotonic time;
- age/stale state;
- associated target `session_id`;
- last protocol/error information.

Updates occur under one narrow synchronization boundary or through immutable
snapshot replacement. HTTP readers never observe a half-updated multi-field
record.

Sender sequence rules from the wire protocol prevent an older publication from
replacing newer cached state. Sequence gaps are diagnostic counts, not requests
to replay replaceable status.

## 7. No high-frequency persistent files

JSON is generated in RAM when HTTP requests are served. The bridge shall not
write a JSON file every second. Default logs and live histories use bounded RAM
deques/rings.

Persistence, if later required, is a separate configured sink with aggregation,
retention and media-endurance policy. It must not be hidden in the HTTP or
serial layer.

Temporary generated assets may use a tmpfs only when an external server truly
requires files. Direct JSON responses remain preferred.

## 8. HTTP API contract

The initial API is versioned below `/api/v1/`:

```text
GET  /api/v1/manifest
GET  /api/v1/health
GET  /api/v1/system
GET  /api/v1/runtime
GET  /api/v1/processes/<process-id>
GET  /api/v1/processes/<process-id>/objects/<object-id>
GET  /api/v1/logs?after=<bridge-sequence>&limit=<n>
POST /api/v1/processes/<process-id>/objects/<object-id>/commands/<command>
```

GET is observational and has no target side effects. Mutations use POST and an
explicit state such as `enabled: true`; there is no toggle endpoint. HTTP may
return `202 Accepted` for a transmitted command, but this means only that the
bridge queued/wrote it. Confirmed target state comes from a later target
publication.

Every live response contains connection metadata:

```json
{
  "api_version": 1,
  "connection": {
    "state": "online",
    "session_id": 1234,
    "age_ms": 82
  },
  "data": {}
}
```

Invalid measurements use JSON `null` plus status/validity metadata. JSON NaN,
Infinity and magic fabricated values are forbidden. Units and scaling are
declared in the API schema; decoded JSON uses physical values where they are
unambiguous.

Time is represented as UTC ISO-8601 where wall time exists, and as explicit
uptime/age otherwise. The browser owns locale and timezone presentation.

Live responses use `Cache-Control: no-store`. Static fingerprinted assets may
use long caching. HTTP access logging for one-second live reads is disabled or
aggregated; errors and configuration changes remain observable.

## 9. Manifest exposed to JavaScript

The bridge combines target-heartbeat identity, the target process manifest and
its codec support. It does not claim a process is usable merely because the MCU
advertised it.

Example:

```json
{
  "application_id": 260009,
  "processes": [
    {"id": 1, "supported": true},
    {"id": 2, "supported": true},
    {"id": 128, "supported": true,
     "renderer": "l260009"}
  ]
}
```

The numeric example is illustrative; actual application IDs come from the
project identity source of truth and are not invented in Python.

An unsupported LunaPLC version produces identity/compatibility information only;
the bridge sends no process commands and does not expose unknown raw payload as
trusted process data.

## 10. Log bridge

Decoded log events receive one bridge-local monotonically increasing sequence.
The in-memory log ring has a configured fixed maximum count/byte budget. When
full, oldest display records may be discarded and a dropped count exposed.

The API supports incremental reads using `after`. It returns a `next` cursor,
dropped-before information and bounded results. A browser reconnect does not
force the MCU to replay logs.

Legacy early-boot ASCII may be stored with source `legacy-uart` and unknown
structured severity. It must never be parsed as process values.

## 11. Web serving and dependencies

The Python server serves the static `monitor/web` directory unchanged and the
JSON API. Server-side templates are not used.

The first implementation should prefer Python standard-library facilities plus
`pyserial`. Additional frameworks are justified only by a concrete requirement
such as authenticated multi-user control, WebSockets or a larger API. All
runtime dependencies must be pinned, license-compatible and installable for
offline operation.

The workspace manager provides the compact initial implementation as:

```text
luna.py monitor [UART] [--http-port PORT] [--open-browser]
```

It binds to `127.0.0.1`, owns the selected UART exclusively, keeps live state
in memory and serves the static frontend plus `/api/v1` from one process. The
default UART is `/dev/ttyUSB0`; installations should prefer a stable
`/dev/serial/by-id/...` path. HTTP port `0` lets the operating system select a
free port for automated tests.

## 12. Network and security defaults

Default listen address is `127.0.0.1`. LAN exposure requires an explicit
configuration choice. Cross-origin access is denied by default; frontend and
API normally share one origin.

Before mutating or programming operations are exposed outside a trusted local
engineering host, the bridge requires authentication, authorization, CSRF
protection where applicable, TLS/network placement policy and an audit design.
The absence of safety-critical data does not make actuator commands harmless.

No endpoint provides shell execution, arbitrary file access, raw memory access
or unconstrained serial passthrough.

## 13. Failure behavior

- malformed frame: discard, count, continue synchronization;
- requested snapshot absent: mark state stale; any retry is explicit and bounded;
- serial disconnect: close, retain explicitly stale snapshots, reconnect;
- target reboot: replace session and discard old command observations and
  target-sequence revisions;
- unknown LunaPLC version/process: expose unsupported, do not guess;
- HTTP client overload: bound concurrency/response sizes; never increase UART
  rate;
- browser absent: host heartbeat selects no detailed process; only essential
  target publications continue;
- bridge absent: target PLC operation remains unchanged.

## 14. Verification

Tests shall cover golden frames, CRC corruption, 16-bit length and oversize
rejection, arbitrarily chunked serial reads, multiple frames per read, garbage
before magic, sequence wrap, stale event rejection, session change,
host-heartbeat expiry, RX_PAUSE/RX_RESUME, serial removal, bounded log overflow, JSON
validity and frontend operation against recorded/mock snapshots.

Hardware verification records target CPU/task/ISR load with bridge connected,
disconnected and repeatedly reconnecting. Monitor traffic must not create SPS
deadline failures.

## Qualified release codecs (2026-09-22)

The current bridge explicitly accepts Luna releases 0.1.1 and 0.1.3 with its
existing codec. Unknown releases remain incompatible; a decodable heartbeat
alone does not authorize commands. The prior 0.1.1-only check prevented all
normal polling against the N947 0.1.3 reference despite working USB transport.

Qualification against the N947 reference built Sep 17 2026: normal bridge polling
received identity, manifest, metadata, health, runtime and MCU inventory, with
zero CRC/decode errors. CPU load, image-heap statistics and scheduler timing
were populated. This is a functional exchange test, not USB endurance approval.
Restart a running Python bridge after updating this code; no firmware flash is
needed for this compatibility correction.

The launcher banner identifies Luna-PLC 0.1.3; the monitor also lists the
explicitly supported releases at startup. Timestamped console lines report
connection changes with application/project ID, Luna version and MCU name.
The MCU name is reported when its inventory arrives. An expired heartbeat or
serial disconnect reports `Keine Verbindung`; reconnects are reported again.
Unchanged state produces no additional lines. This observes the cached bridge
state even without an open browser and does not add serial traffic.
