# LunaPLC System Diagnostics Architecture

Status: canonical diagnostics architecture

Accepted multicore follow-on: [shared memory](multicore.md) uses the existing
Luna namespace and device representatives for discovery. Compact driver-owned
reports expose cross-core statistics without a Merker/MID per counter or a
parallel diagnostic directory. A report is a consistent snapshot with freshness
information; authoritative counters remain with their detecting owner. Device
reports are readable after the explicit setup configuration-to-report handoff.
System-message occupancy, high-water use and rejected submissions are bounded
diagnostics. Lifetime-counter rules below remain unchanged.

E31B adds [PIT service and binary panic diagnostics](development/e31b-pit-uart.md).
Health publishes PIT callbacks, gaps over 150 us, maximum gap and callback
cycles, callback durations at least 100 us, maximum tenth callback and DWT
frequency. These are lifetime counters/maxima. A gap is not an exact count of
missed hardware periods. Existing UART IRQ counts stop growing after takeover.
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

For ACK-requesting application traffic, the network also records final
ACK-confirmed deliveries, final failures and the current consecutive run of
each. Intermediate timeouts/retries do not advance those run counters. Targets
may use them to implement local hysteresis without reconstructing transaction
outcomes from unrelated cumulative counters.

Every received NACK emits at least a Luna WARNING by default. A network that
explicitly aggregates expected peer unavailability may keep
`NACK(BUFFER_OVERFLOW)` counter-only; other NACK reasons retain normal warning
reporting. Further escalation is reason- and project-policy-specific.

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
- UART ISR service-budget exhaustion;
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

## 5. System-report consumers

Human-readable target-local reports are temporary application diagnostics, not
the canonical long-term monitoring interface. The compact process-oriented
interface is defined by the [Luna Monitor architecture](monitor/README.md). It
transfers fixed binary snapshots and leaves JSON/text presentation to an
external bridge or a controller-owned HTTP implementation.

Where technically available, it should cover:

### System

- uptime;
- CPU utilization;
- scheduler/realtime diagnostics.

CPU load is not a substitute for scheduler deadline monitoring. The binding
load-window, phase-budget, reserve and overrun rules are defined in
[realtime execution and interrupt rules](realtime-execution.md). A compact CPU
report presents the one-second average and the highest documented short-window
load from that second; scheduler diagnostics separately retain task/phase
budget events, FastRun service gaps and Main-frame overruns.

Scheduler reporting distinguishes callback-budget overruns, reserve use,
hardware ticks for which FastRun could not execute, dropped FastRun executions,
extended Main cycles and dropped 10 ms Main frames. It also exposes whether one
continuous Main recovery is active and how many complete frames remain before
the five-frame/50-tick FATAL limit. It also counts Main callback invocations
which completed in the third and fourth 10 ms frame of their active cycle.
Separate extensions never accumulate into FATAL. These are separate
cumulative/state fields: a slow callback or missed
FastRun opportunity is not silently reported as a dropped Main frame.

The authoritative uptime is `cLuna::ms()`, advanced only by the 1 kHz hardware
timer ISR before scheduler wakeup. Diagnostic consumers snapshot this clock;
they do not derive uptime from completed scheduler loops or consumed semaphore
tokens.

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

The scheduler exposes a fixed one-second runtime snapshot. A Luna Monitor health
service may publish it under its Process ID in compact binary form once per
second; a temporary
target-local formatter may consume it at a slower bounded cadence. Both use the
same authoritative provider. LunaOS does not require a reporting client for
correct operation.

For Runtime details, the scheduler additionally provides bounded read-only
snapshots of its setup-fixed entries, keyed by stable task/service and callback
IDs. A consumer copies diagnostic values by index or from a fixed published
snapshot; it never receives mutable scheduler internals. A bounded execution
trace may be exposed by the same provider. Likewise, interrupt diagnostics use
cumulative or centrally published interval snapshots that multiple consumers
can read without resetting one another's state.

The current CPU provider measures non-idle time at Zephyr's architecture idle
boundaries using the target timing counter. Its exact window, peak definition
and separate Luna callback measurement are specified in
`realtime-execution.md`. A target on which that provider cannot be enabled or
validated reports `n/a`; one target's low-level counter must not be silently
treated as a portable fallback.

---

## 6. Diagnostic provider model

Diagnostic providers feed bounded consumers. A human-readable report may stream
to a writer/sink; a Luna Monitor service may encode the same authoritative state
into a fixed wire record. Neither consumer owns or resets subsystem counters.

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

The monitor service/provider boundary remains allocation-free and sealed before
RUN as specified in
[Monitor Process/Service Architecture](monitor/service-architecture.md). Text
formatters remain optional sinks and shall not become the source of truth.

---

## 7. Diagnostics invariants

1. The detecting layer owns each authoritative event update.
2. Cross-layer attribution does not move validation responsibility.
3. Counters are monotonic and bounded.
4. Reports use snapshots instead of resetting counters.
5. Diagnostics never retain packet payloads or create hidden traffic queues.
6. FATAL handling never depends on successful report output. A centrally
   configured bounded diagnostic cooldown may attempt to drain preallocated
   output before the selected halt/restart action, but sink failure must not
   prevent that action.
7. Future providers are registered during setup and immutable during RUN.
8. Reports use a bounded sink or fixed binary writer rather than a large heap
   object.

## 8. UART diagnostic output and realtime isolation

Targets that select a UART as a Luna diagnostic sink should book that UART
through the canonical `cUART` device abstraction. Protocol UARTs remain
separate bookings: a debug backend must not introduce terminal formatting,
line-oriented behavior or logger ownership into a DeSAB byte channel.

During normal operation the Zephyr logger uses deferred mode. Its Luna backend
submits each bounded text event through the Luna Monitor Logging Process. The
monitor assigns Process/Sub ID and sequence, encodes length/CRC and offers the
complete frame to the preallocated cUART TX ring. The ring remains SPSC relative
to its UART consumer (E31B PIT, otherwise UART ISR); multiple thread-side publishers are serialized by a
non-blocking producer gate. Ring exhaustion or producer contention drops the
attempted event and increments diagnostics at the owning policy boundary.
Neither source waits for FIFO space, TX completion, a semaphore or another
thread. Thus a diagnostic burst cannot consume an SPS cycle merely because
physical transmission is slower than message generation.

On generic UART-IRQ targets the stock Zephyr polling UART backend may provide early-boot output. Once a
target successfully books and attaches its cUART diagnostic sink, ownership is
handed over by disabling that backend. With `CONFIG_LOG_PRINTK`, `printk` also
enters Zephyr logging. E31B instead disables the stock backend at build time,
explicitly enables `LOG_OUTPUT`, and detaches console hooks during Luna backend
attachment, so no old backend invocation can resume after runtime takeover.
Direct libc `printf` or polling UART output is forbidden
in realtime callbacks. Non-log ASCII and binary data may continue to use the
ordinary non-blocking cUART API, but each bounded chunk must pass through its
shared producer gate. No normal producer may bypass that gate and write the
hardware concurrently, because doing so could split a monitor frame. The
ungated single-byte `writeByte()` path is therefore not a valid concurrent
normal-output path unless it is adapted to participate in that gate.

FATAL handling is a separate mode because Zephyr invokes the policy with
interrupts locked. cUART then disables its TX IRQ, drains already published
ring entries, and emits Zephyr's final panic records with single-attempt FIFO
operations until one absolute deadline. A stalled UART causes remaining bytes
to be discarded; it never extends the halt/restart decision indefinitely.

The L260009 E31B image uses LPUART0 with a 1024-byte RX ring and an 8192-byte TX
ring. The RX capacity absorbs bounded host bursts while the
FastRun parser consumes a capped byte count and routes at most one complete
packet per tick. Luna Monitor sends advisory `RX_PAUSE` before the RX high-water
mark becomes an overflow and `RX_RESUME` after it is empty. The application no
longer formats periodic operator tables or owns an ASCII menu; it exposes fixed
binary state through its registered monitor service/Process ID. LPUART8 remains
exclusively the DeSAB link to the Verdin M4.

Unlike a loss-intolerant DeSAB transport, the optional Luna Monitor UART does
not install cUART's FATAL-overrun latch. Monitor RX overrun discards the damaged
candidate, increments diagnostics and resynchronizes; an engineering client is
never a hard-realtime dependency. This transport-specific policy does not make
generic or DeSAB UART overrun non-fatal.

Historical image behavior (superseded for MCU-capability-v1 firmware by
[MCU-platform heap accounting](development/mcu-platform-and-watchdogs.md)):
The E31B health provider obtains common-libc allocator statistics through
Zephyr's public `malloc_runtime_stats_get()` API. Free RAM is the currently free
portion of the usable, automatically sized malloc arena. The total field is the
complete SRAM region assigned to the Zephyr image by `CONFIG_SRAM_SIZE`—288 KiB
for this E31B target. Consequently, external presentation can treat the
statically linked image, fixed stacks, BSS, setup allocations and allocator
metadata as occupied RAM. Failure to obtain a valid snapshot is transmitted as
invalid, never as a fabricated zero value. Runtime heap statistics remain a
target-local facility until LunaOS defines a portable memory provider.
