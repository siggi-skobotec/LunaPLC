# L260009 sensor status path

This document defines the application-specific status link from the E31B to
the existing Torizon HMI. It does not change the generic DeSAB packet format or
the MOTORTECH device protocol.

## Data path and ownership

```text
E31B ports 2..9
  -> DeSAB user port 0x0100 over LPUART8
  -> M4 UART4 receive service
  -> bounded M4 RPMsg queue
  -> Linux status-bridge
  -> one complete seven-slot HTTP snapshot (optional reserve replacement)
  -> sps_data.php / APCu RAM
```

The E31B application owns sensor sampling and validity. The M4 validates and
forwards opaque application records after DeSAB has terminated. The existing
Linux status-bridge owns cycle assembly and HMI naming. The PHP/HMI code remains
the owner of its RAM and persistence policy.

All runtime queues are bounded. A batch that cannot enter the E31B transmit
pool, the M4 queue, or the Linux publisher is dropped. No layer waits from a
PLC cycle for an external peer.

## Current batched payload

Each DeSAB payload carries one quantity for every physical sensor port:

| Byte | Field | Encoding |
| ---: | --- | --- |
| 0 | quantity | `1=temperature`, `2=NOx`, `3=O2`, `4=sensor status` |
| 1 | validity | bit 0 maps port 2 through bit 7 mapping port 9 |
| 2..17 | values | eight signed `int16_t`, little endian, port 2..9 |

Each measurement payload is 18 bytes. Native structure layout is never put on the
wire. Temperature uses degrees C x10, O2 percent x10 and NOx ppm x10. A clear
validity bit means the corresponding encoded value is zero and must not be
used. Negative O2 and NOx values are clamped to zero; negative temperatures
remain representable.

The sensor-status payload is the compact exception: byte 0 is `4`, followed by
one status byte for each port 2..9, for a total of nine bytes. In each status
byte bits 0..2 carry the MOTORTECH state (`not-present=0`, `pre-heat=1`,
`wait-for-drw=2`, `heating=3`, `operating=4`, `malfunction=5`), bit 3 marks
DATA1 values valid, bit 4 recent CAN communication, and bit 5 requested power.
Bits 6..7 are reserved and zero.

A temperature is valid when its UART sample is valid, finite and no older than
three seconds. NOx and O2 are independently batched but currently share the
MOTORTECH DATA1 validity condition: the sensor must be operating and its DATA1
values valid. The fourth packet carries state and power/communication flags;
the monitor additionally exposes detailed device diagnostics.

## Timing and buffering

One cycle transmits temperature at 0 ms, NOx at 200 ms, O2 at 400 ms and sensor
status at 600 ms. The next temperature batch is due exactly one second after
the preceding temperature deadline. All four packets use DeSAB port `0x0100`
and are sent without ACK request or retry. They are replaceable telemetry: loss
of one batch is tolerated until the corresponding batch in the next cycle.

The M4 receiver now accepts the three measurement batches and status batch.
It copies them into its eight-entry queue without waiting. The Linux bridge
assembles only ordered temperature/NOx/O2/status trains spanning at most 900 ms
of M4 reception time. Missing/duplicate/out-of-order parts discard the train;
the next temperature starts a fresh train. This is not simultaneous sampling:
the four quantities deliberately originate up to 600 ms apart. The M7 wire
format has no common cycle ID; no stronger atomic-cycle guarantee is claimed.

### M4/Linux envelope, version 1

RPMsg TTY exposes a byte stream. Each worker transmission consists of ASCII
`L9B1`, a little-endian uint32 M4 receive uptime in ms, a uint8 payload length
(18 or 9), the unchanged E31B payload, and a little-endian CRC32C over all
preceding envelope bytes. Maximum size is 31 bytes. CRC uses the existing
Castagnoli primitive, initial/final XOR 0xffffffff. Timestamp arithmetic is
wrap-safe. Framing/CRC are performed by the non-realtime RPMsg worker, not ISR.
Linux handles fragmented/coalesced reads and resynchronizes bytewise on invalid
length/CRC. Reads are limited to 256 bytes with at most 30 retained partial bytes.
This replaces the old unframed M4/Linux records; M4 and bridge must be deployed
together. It does not change E31B/M7, DeSAB, UART framing or the HTTP API.

The bridge publishes its latest complete snapshot at most once per second.
After three seconds without a complete train it publishes all seven slots as
`unavailable` with zero values, rather than presenting stale readings as live.
HTTP timeout is 500 ms. No durable sensor-value queue is introduced. Diagnostics
every 30 seconds expose cumulative frame/CRC/resync/incomplete/complete counts,
mapping changes, HTTP errors, stale publications, reopen/handshake errors,
maximum HTTP duration, snapshot age and the seven physical port assignments.

### Reserve replacement and naming

Default slots 1..7 map physical ports 2..8. Only when **exactly seven** occupied
ports are detected **including port 9**, the missing regular port may be
removed and the ascending remaining ports compacted to seven slots. Without
reserve, or with fewer/more than seven occupied ports, the mapping stays
unchanged. A fresh valid temperature OR recent CAN communication establishes
occupancy; invalid gas values during preheat do not make a slot absent.

The candidate must remain stable for 30 seconds of complete trains and the
bridge must have observed data for at least 120 seconds (bringup grace). Gaps
over three seconds, incomplete trains and reconnects reset candidate stability.
Once reserve replacement is selected it remains fixed for the bridge process
lifetime, including RPMsg reconnects. Restarting the bridge relearns placement.
This is an operational heuristic, not proof of physical absence; an extended
communication fault can qualify as the failed slot deliberately being replaced.
Power-off requests and sensor controls are not remapped or sent by this bridge.

Example: missing port 5 with reserve populated maps slots to `2,3,4,6,7,8,9`.
Temperature, NOx, O2 and state always move together. Names remain `1_1`..`1_7`
as in the previous publisher; existing PHP/HMI naming stays untouched.
Independent valid temperatures are retained during gas warmup. Because PHP
averages all three fields of `operating` slots, operating state with any invalid
quantity becomes `invalid`; invalid values are zero, never used as valid samples.

Host regression tests: `php tests/scripts/test_status_batches.php`.
The test is independent of UART/HTTP and can run in the deployed PHP image.

The `sps_data.php` and `hmi_data.php` endpoints exchange transient snapshots
through APCu. Their high-frequency requests are excluded from Apache access
logging. The bridge emits only one summarized diagnostic line every 30 seconds;
it does not persist individual sensor records.

## E31B-to-M4 link health

Because current telemetry deliberately requests no ACK, its delivery cannot be
inferred from DeSAB ACK/timeout counters. Transport integrity and local queue
exhaustion counters remain meaningful. The previous ACK-based `M4 Online` /
`M4 Offline` policy is not driven by these packets; a replacement end-to-end
health indication must be selected when the M4 batch consumer is implemented.

The current E31B stability baseline, residual timing load and required
instrumentation are tracked in
[L260009 E31B stability follow-up](l260009-e31b-stability-todo.md). In
particular, scheduler continuity alone is not evidence that every batch reached
the M4 or Linux endpoint.
