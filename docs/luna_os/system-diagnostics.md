# LunaPLC System Diagnostics Architecture

Status: canonical diagnostics architecture
Scope: ownership of diagnostic events and counters, future health evaluation
and streaming system reports.

General WARNING, ERROR and FATAL semantics remain defined in
[Error Handling](error-handling.md). Subsystem documents define which events
they detect and report.

---

## 1. Principles

Diagnostics must make bounded runtime behaviour visible without becoming a new
runtime dependency or hidden queue.

Rules:

- the layer that detects an event owns the authoritative event/counter update;
- counters are bounded fixed-width monotonic lifetime counters;
- counters are not periodically reset;
- reports calculate rates/deltas from snapshots;
- diagnostics do not retain packet payloads merely for reporting;
- realtime paths do not format large reports, allocate heap or perform
  unbounded traversal;
- reporting failure never changes the required failure response.

Counter wraparound must be handled by snapshot-difference logic rather than by
periodically resetting runtime counters.

The current communication model provides at least the stable event concepts:

```text
transmitted, received, ack, nack, timeout, retry
frame_error, crc_error, oversize_frame
tx_bytes, rx_bytes, aborted_frame, resync_event
uart_hw_error, uart_rx_overrun, transport_rx_overflow
control_tx_exhausted, ingress_route_mismatch
```

Concrete C++ member spelling may follow repository conventions, but no listed
event may disappear or be silently merged with a semantically different event.

---

## 2. DeSAB network diagnostics

Each `cLunaNet` owns or aggregates monotonic counters for at least:

- packets transmitted and received;
- valid ACK received;
- valid NACK received;
- timeout and retry;
- TX-pool reservation/full events and control-TX exhaustion;
- TX-pool current use and high-water mark;
- unknown-source discard;
- service acceptance failure;
- route/transport submission failure;
- incompatible V1 profile and hop-limit rejection;
- unexpected/late or malformed ACK/NACK;
- ingress/route mismatch.

Generated ACK/NACK may use separate directional counters; they must not be
folded ambiguously into the canonical received `ack`/`nack` transaction
counters. A successfully transmitted network packet is counted at confirmed
physical transport completion. A received network packet is counted only after
complete packet-layer structural/CRC validation; later admission rejection has
its own reason counter.

ACK, NACK, timeout and retry are network-layer events even when they are also
attributed to the selected ingress/egress device for diagnosis.

Every received NACK also emits at least a Luna WARNING using an appropriate
DeSAB error code. Further escalation is reason- and project-policy-specific.

---

## 3. Transport-device diagnostics

Every DeSAB transport device has one stable monotonic diagnostic record. The
record exposes at least:

- packets transmitted and received;
- ACK and NACK attributed to this link;
- timeout and retry attributed to this link;
- frame errors;
- CRC errors attributed to this ingress link.

For UART it additionally includes:

- TX/RX bytes;
- TX/RX frames;
- frame errors;
- oversize frames;
- aborted frames;
- resynchronization events;
- UART hardware/line errors;
- UART/FIFO/RX-ring overrun;
- transport RX overflow/lost bytes;
- physical TX failure.

The record may be updated through narrow diagnostic hooks by the layer that
detects the event. The packet layer still owns CRC validation, and `cLunaNet`
still owns ACK/NACK/timeout/retry. Ingress/egress metadata allows those layers
to attribute the event to the device record without moving protocol logic into
the device.

The authoritative detection points are:

| Event | Authoritative detecting/counting layer |
|---|---|
| raw `tx_bytes` / `rx_bytes`, UART hardware error/overrun | `cUART` |
| frame, abort, resync, oversize, transport overflow | `cDeSAB_UART_Device` |
| CRC error | packet layer, optionally attributed to ingress device |
| profile/hop/source/route/service admission | `cLunaNet` |
| ACK, NACK, timeout, retry, control-TX exhaustion | `cLunaNet` |

An aggregate view references or snapshots these authoritative counters. It does
not increment another copy when the same event crosses a layer boundary.

---

## 4. Health state

The initial implementation records counters and explicit hard errors but does
not automatically derive health from error rates.

A future bounded policy may expose states such as:

```text
GOOD
WARNING
MALFUNCTION/BAD
```

> **TODO(LunaPLC):** Define per-event thresholds, time windows, cooldown and
escalation rules for automatic device/network health, including repeated frame,
CRC, oversize and `control_tx_exhausted` events. Monotonic counters and
immediate hard-error paths are sufficient for initial diagnosis; automatic
classification is required when operators or SPS logic consume health states.

> **TODO(LunaPLC):** Define decay/recovery and BAD-to-GOOD transitions before health
can recover automatically. The current version avoids claiming recovery from
historical counters; automatic reconnect/hotplug behaviour would require an
explicit recovery contract.

---

## 5. Future system report

LunaPLC will later emit a periodic system report at a configurable interval,
initially expected to be approximately 60–120 seconds.

Where technically available, it should cover:

### System

- uptime;
- CPU utilization;
- scheduler/realtime diagnostics.

### Memory

- RAM use;
- heap use;
- heap high-water mark;
- other target-relevant bounded-memory statistics.

### Networks

- TX/RX;
- ACK/NACK;
- timeout/retry;
- TX-pool occupancy/high-water use;
- error statistics.

### Devices

- TX/RX bytes and frames;
- frame and CRC errors;
- hardware errors;
- current health state when health evaluation exists.

> **TODO(LunaPLC):** Implement the periodic report only after the scheduler-safe
collection cadence and output sink are defined. Current counters can be read
manually; regular operational reporting requires bounded scheduling and output
backpressure.

> **TODO(LunaPLC):** Add portable CPU, RAM and heap providers when each supported
architecture exposes trustworthy measurements. The current heterogeneous MCU
set has no single reliable implementation; inventing one value would produce
misleading reports.

---

## 6. Streaming report model

The future report is streamed to a bounded writer/sink. It is not first
assembled as one large heap string.

```text
SystemReport writer/sink
    <- Luna core diagnostics provider
    <- memory diagnostics provider
    <- network diagnostics provider
    <- device diagnostics providers
    <- future subsystem providers
```

Providers are registered during setup and remain fixed during RUN. They do not
create runtime plugin/hotplug topology.

> **TODO(LunaPLC):** Define a small allocation-free diagnostics-provider and
writer/sink contract before the periodic report is implemented. Direct manual
counter access is sufficient today; adding more subsystems without a common
streaming contract would otherwise force report-generator refactoring.

---

## 7. Diagnostics invariants

1. The detecting layer owns each authoritative event update.
2. Cross-layer attribution does not move validation responsibility.
3. Counters are monotonic and bounded.
4. Reports use snapshots instead of resetting counters.
5. Diagnostics never retain packet payloads or create hidden traffic queues.
6. FATAL handling never waits for report output.
7. Future providers are registered during setup and immutable during RUN.
8. Future reports stream through a bounded sink rather than a large heap object.
