# LunaPLC DeSAB UART Transport

Status: canonical UART-transport guideline

E31B hardware servicing is qualified by the
[10-kHz PIT/UART contract](../development/e31b-pit-uart.md): after Zephyr setup,
Luna exclusively polls FIFOs into the same rings. UART0's stock logger and
console relinquish runtime ownership to the existing Luna Monitor adapter.
This is the defined target-specific exception to the older console separation
description below; protocol framing, ring sizes and overflow policy do not change.
Scope: boundary between `cPackage`, `cDeSAB_UART_Device`, generic `cUART` and
Zephyr UART hardware.

Packet structure and CRC are defined in
[Packet Structure](packet-structure.md). Network-owned packet resources,
ACK/retry and service dispatch are defined in
[Stack and Network Architecture](stack-architecture.md).

---

## 1. Layer boundary

```text
cPackage
    canonical DeSAB header + payload + CRC byte stream
        |
        v
cDeSAB_UART_Device
    framing, masking, frame assembly and transport recovery
        |
        v
cUART
    generic asynchronous bytes
        |
        v
Zephyr UART hardware
```

`cUART` and `cDeSAB_UART_Device` are deliberately separate.

`cUART` may also serve Modbus, motor controllers, diagnostics or raw serial
protocols. It must not know DeSAB markers, packet fields, CRC, routes or
services.

`cDeSAB_UART_Device` treats the packet-layer serialized bytes as opaque. It
must not calculate or validate CRC, inspect ports, interpret payloads, select
routes or dispatch services.

---

## 2. Ownership

```text
Zephyr
    owns const struct device

Luna Device Registry
    owns cUART and its small hardware byte buffers

cLunaNet
    owns cDeSAB_UART_Device

cDeSAB_UART_Device
    books/references cUART non-owningly
    owns transport parser/encoder state
    owns its RX transport frame buffer
```

`cLunaNet` owns the RX working `cPackage` and central TX packet pool. The UART
transport owns no complete-packet queue.

The booked UART and its registry storage must outlive the transport device.
Booking and ownership are fixed before `cLunaNet::up()`.

### Current rule: console separation

Only UART instances used exclusively by Luna protocol users are represented and
booked as Registry-owned `cUART` objects. A UART selected as Zephyr console/log
backend is already platform-owned and must not also be exclusively booked as a
Luna `cUART`. The current sensor's interactive calibration diagnostics use the
Zephyr console UART directly; both participating DeSAB links use separate,
Registry-owned and exclusively booked UART instances.

**Reason:** installing the Luna IRQ callback on an already active console while
claiming exclusive booking would create two operational owners and permit
interleaved TX semantics outside the booking contract.

**Future direction:** a dedicated diagnostic device/console adapter may be
published through the Registry when its sharing and booking contract is defined.

---

## 3. `cUART` contract

`cUART` provides a bounded generic asynchronous byte interface. Its small RX
and TX rings decouple IRQ/hardware progress from the 1-kHz Luna processing
context.

The generic API must support, with explicit results:

- device readiness and setup/configuration;
- available RX byte count and nonblocking byte reads;
- available TX capacity and nonblocking bounded byte writes;
- starting/kicking TX after bytes are queued;
- distinguishing software-buffer empty from physical TX completion;
- latched UART hardware/FIFO/RX-ring errors and counters;
- safe access from the defined IRQ/1-kHz producer-consumer contexts.

The buffer sizes are target configuration values. A practical initial target is
the number of bytes transferred in roughly 10 ms at the configured baud rate.
They are not DeSAB frame buffers.

`cUART` must never silently discard overflow without recording and escalating
the condition.

---

## 4. Transport RX buffer

The RX storage levels are distinct:

```text
UART hardware FIFO
    -> small cUART RX byte ring
    -> cDeSAB_UART_Device transport buffer/parser state
    -> one complete decoded frame
    -> cLunaNet RX working cPackage
```

`cUART` buffers only IRQ/hardware timing. Partial frames live exclusively in
`cDeSAB_UART_Device`; the RX working packet is not touched until a complete
frame is available.

`cDeSAB_UART_Device` owns bounded storage for one incomplete decoded transport
frame across 1-kHz cycles. Complete frames are dispatched synchronously and are
not queued. Multiple wire frames arriving between cycles remain as bytes in the
bounded `cUART` RX ring and are drained in order. Only the transport layer knows
START, END, ABORT, masking and parser synchronization.

The current pragmatic decoded-frame sizing rule starts with
`MAX_DESAB_PAYLOAD`, adds the 19-byte packet header and four-byte CRC, then adds
approximately 25 percent malformed/oversize headroom. UART framing and escape
expansion are streamed and therefore do not enlarge this decoded buffer.
Inter-tick and multiple-frame capacity belongs to the generic UART byte ring.
The configured constant must state unambiguously whether it counts encoded
wire bytes, decoded packet bytes or frame slots. It is supplied only through
the authoritative configuration boundary in
[Stack and Network Architecture](stack-architecture.md).

### Current rule: byte capacities

`LUNA_DESAB_TRANSPORT_DECODED_FRAME_BYTES` counts decoded bytes between START
and END, including the packet-layer header, payload and CRC. It is 80 bytes on
the current production targets. The generic UART RX and TX rings each contain
128 storage bytes (127 usable entries with the current SPSC representation).
At 115200 baud this gives approximately 11 ms of byte-level decoupling.

**Reason:** the maximum V1 packet is 63 decoded bytes. The transport allocation
therefore has explicit malformed/oversize headroom, while the UART ring—not a
queue of complete packet objects—absorbs normal inter-tick bursts.

**Future direction:** derive these sizes from generated link configuration and
measured worst-case scheduler latency when additional peers, faster links or
larger packet profiles are introduced.

The transport is not required to buffer a complete theoretical worst-case
escape expansion because encoding and decoding are streamed. A decoded frame
that exceeds configured capacity is handled as oversize. A future higher-rate
or less controlled transport profile must revisit the ring and frame sizing
formula rather than silently enlarge runtime storage.

No partial frame occupies `cLunaNet`'s RX working packet.

---

## 5. Cyclic processing

Transport devices are not independent scheduler entries.

```text
Luna 1-kHz FastTrack
    -> central DeSAB network container
        -> cLunaNet
            -> active cDeSAB_UART_Device instances
```

One bounded device-processing call advances both directions:

### RX

1. consume at most the configured RX-byte budget from `cUART`;
2. advance the persistent transport parser;
3. retain an incomplete frame inside the transport;
4. deliver a complete decoded byte sequence to the packet layer;
5. synchronously hand a validated packet to `cLunaNet`.

### TX

1. inspect available `cUART` TX capacity;
2. request canonical bytes from the packet-layer serializer;
3. apply transport masking/framing incrementally;
4. enqueue only as many bytes as fit and as the per-tick TX budget permits;
5. preserve encoder position for the next cycle;
6. report final physical completion before releasing the borrowed packet.

A tick boundary has no wire meaning. Parser and encoder state persist across
ticks.

The per-tick byte budgets are mandatory WCET bounds and must exceed the maximum
wire ingress/egress rate at the configured baud rate. For the current 115200
baud link, the wire maximum is 11.52 bytes/ms (8N1). Both directions therefore
use 16 bytes per 1-kHz call. Frames may span calls; parser and serializer state
already persists for precisely this reason. The 128-byte UART ring absorbs a
temporary backlog while the positive 4.48-byte/ms service margin drains it.

---

## 6. UART transport markers

The canonical markers and data escapes are:

```text
A5 A0    ABORT
A5 A1    START
A5 A2    escaped original AA
A5 A3    escaped original 55
A5 A4    escaped original 0F
A5 A5    escaped original A5
A5 AA    END
```

They exist only on the UART transport and never appear in the canonical raw
DeSAB packet.

### START outside a frame

Begin a new frame.

### START inside a frame

Discard the incomplete previous frame, increment resynchronization diagnostics
and immediately begin the new frame.

### END inside a frame

Complete the current frame and present its decoded bytes to the packet layer.

### END outside a frame

Ignore.

### ABORT inside a frame

Discard the current frame and increment the aborted-frame counter.

### ABORT outside a frame

Ignore.

Unknown control sequences inside an active frame invalidate that frame. The
parser discards it and waits for the next valid START.

---

## 7. Masking

For ordinary packet bytes:

```text
wire_byte = packet_byte XOR 0xAA
```

This reduces electrically unfavourable common binary patterns such as long
sequences of `0x00` or `0xFF`. It is not a complete line code and does not try
to optimize every possible transition pattern.

The original packet bytes `AA`, `55`, `0F` and `A5` use their complete two-byte
escape representations from the table above. Escape bytes are not XOR-masked a
second time.

The mapping is reversible and collision-free: an ordinary XOR result could be
`A5` only for original byte `0F`, which is escaped. Consequently no ordinary
encoded byte can introduce a control prefix, and the second-byte assignments
for ABORT, START, four data escapes and END are unique.

---

## 8. Frame-size and resynchronization errors

An active frame that grows beyond the configured maximum without a valid END is
a malformed transport stream:

```text
discard frame
increment oversize_frame and the authoritative frame-error diagnostics
raise Luna WARNING
enter discard/wait-for-START state
resynchronize on the next START
```

This is not automatically a local realtime FATAL because no required local
byte-consumption deadline has necessarily been missed.

No larger capture buffer is allocated to finish or CRC-validate the oversized
frame. Repeated oversize/frame errors are evaluated later by the common device
health policy; one event is not FATAL.

This path assumes every received byte was consumed. Loss caused by a UART FIFO,
`cUART` ring or transport ring overflow remains the separate FATAL realtime
invariant violation defined below.

The oversize detector is the sole event source. It may update both the specific
`oversize_frame` counter and a documented aggregate `frame_error` counter at
that same site; other layers must not recount the event.

Partial, malformed or untrusted data is never delivered upward.

---

## 9. UART error handling

General WARNING/ERROR/FATAL meaning comes from
[Error Handling](../error-handling.md).

### ABORT

ABORT is a valid transport command, not a hardware error. It discards the
current frame.

### Parity

The current DeSAB UART profile does not use parity. Packet CRC provides
packet-integrity detection.

### Framing and line errors

A UART framing/line error:

- invalidates the active frame;
- increments monotonic diagnostics;
- resynchronizes the parser;
- may later trigger WARNING, ERROR and device MALFUNCTION/BAD according to
  configured thresholds and project policy.

Thresholds, time windows and recovery rules remain future diagnostics work.

### Hardware/FIFO/software RX overrun

UART hardware/FIFO overrun, `cUART` RX-ring overflow or loss of already accepted
transport bytes is always FATAL. It means Luna failed to consume the
deliberately bounded configured input within its realtime contract.

`cUART` is the authoritative detector and counter for UART/FIFO/ring overrun.
Its IRQ path increments the atomic counter and latches only the preallocated
fatal code/detail. `cDeSAB_UART_Device` mirrors that counter into transport
diagnostics but does not report the same fatal event a second time. A
transport-owned accepted-byte overflow uses the analogous transport-owned
counter and fatal hook.

### Broken/stuck line and severe hardware failure

The transport records/reports the condition through the central Luna error
policy. Current runtime has no hotplug/disconnect recovery. Machine-specific
escalation is project policy.

> **TODO(LunaPLC):** Define bounded disconnect detection, reconnect/reset,
parser reinitialization and health recovery before a transport may return from
a broken/stuck-line state during RUN. The current static wired SPS assumes no
hotplug and escalates severe hardware failure through the central error policy.

A fatal path never waits for a NACK or diagnostic transmission.

---

## 10. TX transport state

`cDeSAB_UART_Device` may retain only:

- a non-owning reference to the currently active net-owned TX package;
- a packet-serializer cursor;
- framing/masking state;
- current byte/escape position;
- physical-completion state;
- bounded transport diagnostics.

It does not own a queue of complete `cPackage` objects and does not build a
second complete encoded frame. When the small `cUART` TX ring is full, encoding
pauses until later capacity becomes available.

The transport must not report completion merely because its software ring is
empty. It reports final physical success/failure only when the UART/hardware
contract says the transmission is complete and it no longer references the
network packet.

ACK/NACK, retry and timeout remain entirely in `cLunaNet`.

---

## 11. Diagnostics

Each transport device exposes monotonic lifetime counters appropriate to its
layer, including at least:

- raw TX/RX bytes;
- transmitted/received transport frames;
- transmitted/received DeSAB packets attributed to this device;
- ACK, NACK, timeout and retry attributed by `cLunaNet`;
- CRC errors attributed by the packet layer;
- `frame_error`;
- `oversize_frame`;
- `aborted_frame`;
- `resync_event`;
- UART hardware/line errors;
- UART RX overrun;
- transport RX overflow/lost bytes;
- physical TX failure.

Packet CRC is checked in the packet layer. Its `crc_error` event may still be
attributed to and shown with the ingress transport device. Likewise, network
transaction counters remain detected by `cLunaNet`; making them visible in the
device diagnostic record does not move ACK/retry logic into the transport.

Network-level ACK, NACK, timeout, retry and TX-pool counters are owned by
`cLunaNet`, not recalculated by the transport. The common reporting model is
defined in [System Diagnostics](../system-diagnostics.md).

> **TODO(LunaPLC):** Add automatic transport health thresholds, time windows and
GOOD/WARNING/MALFUNCTION/BAD recovery policy. Current monotonic counters make
all events observable; automatic classification is needed when operational
health decisions are enabled.

---

## 12. No UART flow control

The current profile uses neither:

- RTS/CTS;
- hardware flow control;
- STOP/RESUME transport commands;
- UART-level software backpressure.

The MCU and configured link must be selected so the 1-kHz processing model can
comfortably consume the traffic. Increasing hidden queues is not a substitute
for satisfying this realtime assumption.

---

## 13. Transport invariants

1. `cUART` moves generic bytes and has no DeSAB semantics.
2. `cDeSAB_UART_Device` owns UART framing, masking and parser recovery.
3. `cPackage` owns canonical serialization and CRC.
4. `cLunaNet` owns packet pools and ACK/retry state.
5. Partial frames remain inside the transport.
6. The transport never retains a service or network RX working packet.
7. The transport owns no complete-packet TX queue.
8. Parser state survives 1-kHz boundaries.
9. Malformed oversized frames are discarded and resynchronized.
10. Lost UART/accepted RX bytes are a fatal realtime invariant violation.
11. Every damaged frame is prevented from reaching the packet/network layer.
12. Transport devices are processed only through their owning network.
13. Diagnostic counters are monotonic and do not hide overload.
14. The canonical escape table is wire-compatible protocol and must not be
    changed without an explicit compatibility revision.
