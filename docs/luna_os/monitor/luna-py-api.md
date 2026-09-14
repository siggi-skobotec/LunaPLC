# Luna.py Monitor: HTTP API and parallel diagnosis

Status: implemented API v1, September 2026. This is the concrete command/API
reference for `scripts/luna/commands/monitor.py` and `monitor_http_test.py`.
The [bridge architecture](python-bridge.md) describes the ownership contract;
this reference distinguishes implemented behavior from later design goals.

## Start once, attach many clients

From the workspace run:

```sh
./luna.py --offline --no-update-check monitor /dev/ttyUSB1 --http-port 8080
```

Prefer a stable `/dev/serial/by-id/...` path. Only this process opens the UART.
Keep it running while browsers, command-line clients and test programs connect
to `http://127.0.0.1:8080`. A second UART reader is neither needed nor permitted.
Restart the bridge once after updating its Python source. Firmware flashing is
not required for this API extension. Closing a browser does not stop the bridge.

GET requests only copy cached data. They never enqueue commands, request new
MCU samples, change the active view or alter the UART polling rate. The current
bridge keeps the L260009 view selected even without a browser. The design's
future browser-focus arbitration is not implemented.

The service is local-only through Luna.py. It is not an authenticated network
control server. Do not expose it through a public/LAN proxy without a separate
authentication, authorization and transport-security design. Browser and API
clients share the same physical target: existing POST commands affect everyone.
There are at most 16 simultaneous HTTP workers, with a three-second socket
timeout. Excess connections are closed; clients must handle transport failure.

## Routes

All successful GET responses are JSON with `api_version: 1`, `connection` and
`data`. Responses use `Cache-Control: no-store`. Unknown routes return 404.
Unavailable measurements are `null`, not NaN or an invented physical value.
Existing v1 data layouts remain unchanged; new envelope fields are additive.

| Method/path | Data |
|---|---|
| `GET /api/v1/diagnostics` | Complete cached target state plus per-record freshness and revision metadata |
| `GET /api/v1/tabs` | Supported project tab descriptors; System is always implicit |
| `GET /api/v1/system` | `heartbeat`, `identity`, parser `diagnostics`, `panic` |
| `GET /api/v1/health` | Latest health/timing/PIT record, or null |
| `GET /api/v1/runtime` | Latest scheduler runtime record, or null |
| `GET /api/v1/manifest` | Advertised process list |
| `GET /api/v1/processes/128` | `sensors` and `can_buses` dictionaries |
| `GET /api/v1/processes/128/objects/2` | One port, 2–9; null before first sample |
| `GET /api/v1/events?after=0&limit=100` | Bounded structured event history |
| `GET /api/v1/logs?after=0&limit=100` | Bounded decoded text log history |
| `POST /api/v1/processes/128/objects/2/commands/power` | Explicit power command |
| `POST /api/v1/processes/128/objects/2/commands/dewpoint-override` | Explicit override command |

POST takes JSON `{"enabled":true}` or `{"enabled":false}`. The legacy spelling
`virtual-dewpoint` remains an alias. `202` means transmitted/pending observation,
not successful execution by the MCU. Check a later fresh sensor publication.
Malformed arguments return 400, incompatible/offline target 409, full command
queue or unavailable serial actor 503. Never automatically retry a timed-out
POST: its physical effect may already have occurred. There is no raw UART,
shell, memory-write or CAN-reset endpoint. The separately configured application
SMP updater has bounded preview/start/status endpoints documented in
[USB firmware update](usb-firmware-update.md); it never shares the monitor UART.

## Combined diagnostic snapshot

The generic System page and project-adapter split are specified in
[Generic system page](generic-system-page.md). The diagnostic envelope adds
`timing_status` (`level`, `reason`, `window_s`, `frequent_extensions`). Its
`data.metadata` field optionally contains `firmware_version`, `zephyr_version`
and `resources` (`uart`, `i2c`, `can`, each count or null). Metadata has its own
entry in `records`. This is an additive extension, not a rename of existing
project endpoints or identity fields. Unknown projects can use the generic
supported wire codec without being allowed L260009 commands.

```sh
curl --fail http://127.0.0.1:8080/api/v1/diagnostics
```

Envelope fields:

| Field | Meaning |
|---|---|
| `api_version` | Integer HTTP contract version, currently 1 |
| `bridge_id` | Random nonzero 32-bit bridge-instance identifier; changes on process restart, not a credential |
| `generation` | Bridge-local integer incremented on changed target session or regressing target uptime |
| `revision` | Bridge-local increasing publication revision; not increased by GET requests |
| `captured_unix_ms` | Host wall-clock milliseconds at cache-copy time |
| `connection` | Effective connection state, reason, MCU session ID and heartbeat age in ms |
| `event_cursor` | Latest event sequence under the same snapshot lock |
| `records` | Per-record metadata, keyed by `health`, `runtime`, `sensors/2`, `can_buses/0`, etc. |
| `data` | Cached `heartbeat`, `identity`, `manifest`, `health`, `runtime`, `sensors`, `can_buses`, parser diagnostics and optional panic |

Each `records` entry contains `revision`, `generation`, `session_id`,
`received_unix_ms`, `age_ms`, `stale_after_ms` and `stale`. Age uses the host's
monotonic clock, so wall-clock corrections do not affect freshness. A missing
entry means no publication has been recorded in this generation. A null
threshold means session-scoped metadata, not a periodic freshness promise.

The complete cache copy is consistent under one lock, but the MCU records were
**not sampled simultaneously**. Compare per-record ages. `data.connection` is
the stored connection state; the top-level `connection` is authoritative because
it also accounts for heartbeat expiry. `online` alone does not prove every
requested process or measurement is available or valid.

| Record | Current requested/publication cadence | Stale threshold |
|---|---|---|
| Heartbeat | About 1 s | 3 s |
| Health | Request every 2 s | 6 s |
| Runtime | Request every 10 s | 30 s |
| Sensor | MCU proactive publication while L260009 is selected | 3 s |
| Individual CAN bus | One rotating bus request every 2 s: 8 s per bus | 24 s |

Every record is also stale when the connection is not online. These thresholds
describe transport freshness, not process safety limits. For a sensor, its
`thermocouple_age_ms` and `can_age_ms` are source ages at publication; add the
snapshot's host `age_ms` when estimating current source age. Check validity
flags independently. Temperatures use degC, NOx ppm, oxygen percent, durations
explicitly named `*_ms`/`*_us`; utilization is percent. Raw report validity codes
remain in `report_states`. Numeric CAN state values follow the target codec.

On a new target generation the bridge removes prior health, runtime, panic,
identity, manifest, sensor and CAN snapshots and their metadata. Queued commands
are failed. Logs/events survive in bounded history with their original session
and generation. Bridge parser diagnostics are host-owned, not MCU counters;
CRC/oversize counters restart with the UART parser on reconnect.

Without a heartbeat, a received panic can still be decoded; its transport
session may be unknown or the last observed session. Use the panic's embedded
diagnostics for attribution. Session detection cannot prove the exact number
of reboots occurring while the host was disconnected.

## Event and log cursors

Both endpoints return `bridge_id`, connection metadata and:

```json
{"records": [], "next": 42, "oldest": 1, "latest": 42,
 "lost": 0, "cursor_ahead": false}
```

`after` is exclusive. Use returned `next` for the next request. `limit` defaults
to 100 and is clamped to 1–200; negative `after` becomes zero. Invalid integers
return 400. Event storage holds 512 entries; log storage holds 200. Each client
owns its own cursor: reading never consumes another client's records.

`oldest`/`latest` describe retained sequence bounds. `lost` counts overwritten
records between the requested cursor and the oldest retained record.
`cursor_ahead` means the cursor exceeds this ring's latest sequence. Reset the
cursor when `bridge_id` changes; compare bridge IDs even if the old cursor is
numerically plausible. Cursors for logs and events are separate. A client
attaching only for new events can begin with a diagnostic snapshot's
`event_cursor`. Start at zero to request retained history instead.

Events contain sequence, kind, host receive time, target generation/session
and `details`. Implemented kinds:

- `target_generation`: session change or uptime regression (initial contact included);
- `connection`: observed online/stale/disconnected/probing/incompatible/panic transitions;
- `panic`: decoded binary panic record;
- `record_change`: selected status and diagnostic counter changes, with record key
  and `before`/`after` values per field.

Record-change selection includes power/status/CAN-presence/override state,
missed ticks, budget overruns, dropped FastRun/Main frames, recovery counters,
CAN drops/TX errors and fields containing `error` or `overrun`. Ordinary changing
temperatures and successful RX counts do not generate events. Initial samples
are baselines, not inferred changes. Connection expiry is observed by the serial
actor, never by mutating a GET request. Events are sampled observations, not an
exact timestamped record of every MCU transition. Counter decreases are exposed
as decreases, not guessed wraps. CAN-recovery fields are decoded only when the
firmware supplies the extended CAN record; old firmware keeps its original fields.

### CAN recovery extension

Each `can_buses/<bus>` record may additionally contain `tx_pending`,
`pending_age_ms`, `maximum_pending_ms`, `recovery_state`, `recovery_count`,
`recovery_errors`, `ack_errors`, `last_tx_error`, `last_recovery_error`,
`recovery_max_us`, `recovery_tx_counter` and `recovery_rx_counter`.
Recovery states are 0 running, 1 stop worker, 2 cooldown, 3 start worker and
4 latched failure. Counter and timing semantics are defined in the
[CAN recovery guidelines](../devices/can-recovery.md). State/count/error changes
produce ordinary `record_change` events. Polling still occurs once per eight
seconds per bus; short pending/cooldown phases may not be sampled, so inspect
maximums and cumulative counts as well as current flags.

Sensor records add `nox_expected` (valid temperature at most 3000 ms old at
publication) and `nox_missing` (expected but no NOx communication). These are
host-derived installation diagnostics, not a new sensor fault bit. Apply
per-record freshness before displaying them as current. The web page displays
recovery diagnostics and missing expected sensors; no CAN-reset POST is exposed.

## Parallel read-only test tool

While the browser and monitor continue running:

```sh
./luna.py --offline --no-update-check monitor-test --duration 600 --interval 1
```

Options: `--url` (default `http://127.0.0.1:8080`), `--duration` (600 seconds),
`--interval` (1 second), `--timeout` (2 seconds per HTTP request). All timing
arguments must be finite and positive. No UART is opened and no POST is sent.

For a **pure NDJSON stream**, without the workspace launcher's startup banners,
run from the repository:

```sh
python3 -m scripts.luna.monitor_http_test --duration 600 > diagnosis.ndjson
```

Output records have `type` equal to `sample`, `events`, `http_error` or `summary`.
Samples include the complete snapshot and same-generation health counter deltas.
Events are fetched one bounded page per iteration. The tool starts at the
attachment cursor, excludes earlier events, and retains only the previous
snapshot plus aggregate counters in memory. File output occurs only through
explicit redirection; the bridge never creates periodic snapshot files.

Summary fields report actual elapsed time, successful samples, HTTP errors,
non-online samples, lost event records, observed generation changes and sums
of positive observed health-counter increments. Decreasing counters produce
`null` deltas and are not counted as a wrap. Counters are never subtracted
across a bridge/target generation change. A sampling boundary can miss increments
immediately before a reboot, so totals are observed increments, not guaranteed
complete lifetime totals. Health and runtime duplicates are not summed together.

Exit status: 0 means collection completed without HTTP errors, non-online
samples or event loss; 1 indicates such a collection problem or no samples;
2 indicates invalid arguments; 130 indicates interruption. **Exit 0 does not
mean zero MCU overruns or healthy sensors.** Inspect counter increments,
freshness, validity and events for application-specific acceptance criteria.
No statistical confidence or hard realtime guarantee is inferred from polling.
Actual run duration can exceed the requested duration by outstanding HTTP work.

## Verification and compatibility

`tests/scripts/test_monitor_api.py` covers metadata, stale records, generation
boundaries, counter changes, history loss, independent cache copies, parallel
HTML/API access and the HTTP collector against a local fixture. Existing monitor
tests cover decoding and operating-command compatibility. These are host tests,
not proof of physical bus recovery or MCU timing.

The original read-only API requires no firmware/wire change. Optional extensions
below require their advertised firmware capabilities. Future test tools, dashboards and data
collectors should consume this versioned JSON contract instead of scraping HTML
or reopening the UART. Clients must tolerate additive fields, null/missing
records and unsupported target versions. Network authentication, durable history,
SSE/WebSockets and confirmed command-result resources remain separate extensions.
# MCU watchdog extension (2026-09-06)

For firmware advertising Core capability `0x20`, `/api/v1/diagnostics` includes
`data.mcu`: `name`, `recovery` (`unsupported`, `local_soc_reset`,
`host_supervised`), `local_watchdog_armed`, cumulative `feeds` and `failures`,
and `memory_scope: "image_heap"`. `/api/v1/system` also includes `mcu` and
`metadata` (null when unavailable). `records.mcu` carries ordinary freshness
metadata (6 s timeout). Absent capability means absent data, not zero values.
Host-supervised does not attest that Linux supervision is armed. The wire layout
and deployment contract are in [MCU platform and watchdogs](../development/mcu-platform-and-watchdogs.md).

## Persistent dewpoint settings (E31B)

L260009 Process 128 capability `0x40` enables the project EEPROM threshold.
Old firmware retains sensor/override controls, but cannot accept this command.
M4/PHP interfaces are unchanged. There is still exactly one serial owner;
HTML and background clients share the cache and command queue.

```sh
curl http://127.0.0.1:8080/api/v1/processes/128/objects/settings
curl -X POST -H 'Content-Type: application/json' \
  -d '{"temperature_c":140}' \
  http://127.0.0.1:8080/api/v1/processes/128/objects/settings/commands/dewpoint
```

Only JSON integers **30..500** are accepted (booleans, floats and numeric strings
are rejected). HTTP 202 means UART-transmitted / pending observation, **not
persisted**. It includes `sequence`, `bridge_id` (wire host-session ID), target
`session_id` and `generation`. Invalid input returns 400, absent capability or
offline/incompatible target 409, queue/serial failure 503. A timeout has an
unknown physical outcome; never automatically retry it.

The settings GET is read-only, returning the diagnostic envelope and settings
as `data` (null until received). `/api/v1/diagnostics` and
`/api/v1/processes/128` also include `data.settings`:

- `temperature_c`: currently active global threshold, integer °C;
- `persisted`: active value was verified in EEPROM;
- `has_result`, `host_session_id`, `command_sequence`: last completed command;
- `last_error`: signed errno, zero on success;
- `write_attempts`, `failures`, `maximum_us`: MCU lifetime diagnostics;
- `minimum_c=30`, `maximum_c=500`: input limits.

`records.settings` updates every 2 s, becomes stale after 6 s or disconnection,
and is cleared together with settings on target generation change. The project
GET retains its existing compact envelope; use the dedicated settings GET or
full diagnostics for per-record freshness. Polling performs no EEPROM reads or
writes. Hardware errors appear as record-change events through `last_error`.

Startup metadata recovery: the serial actor repeats missing manifest/identity
requests at most every 2 s until received; advertised system metadata is retried
on the same bounded cadence. This recovers automatically after a temporarily
broken host-to-MCU connection, even when proactive heartbeats kept arriving.
GET requests still only read cached data. Operating POSTs are never auto-retried.

To confirm a POST, require the same target generation/session, fresh settings,
`has_result=true`, matching `host_session_id == bridge_id` and
`command_sequence == sequence`, `last_error == 0`, `persisted=true`, and the
requested active value. A matching failed result retains the previous active
threshold. Equal temperature alone is **not** a save acknowledgment.
Only the most recent command result is retained; serialize writes and treat a
superseded/lost result as unknown. The UI waits up to 15 s, without auto-retry.

Storage format, default/initialization/error behavior and the deliberately
limited power-fail protection are specified in
[E31B dewpoint EEPROM](../development/l260009-dewpoint-eeprom.md).
