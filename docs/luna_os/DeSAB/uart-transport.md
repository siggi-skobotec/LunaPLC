# LunaPLC DeSAB UART Transport

Status: canonical UART-transport guideline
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

`cDeSAB_UART_Device` owns bounded storage for incomplete and queued decoded
transport-frame data across 1-kHz cycles. Only this layer knows START, END,
ABORT, masking and parser synchronization.

The current sizing target is approximately 2.5 maximum transport frames. The
exact capacity and whether its configured formula is expressed in encoded or
decoded bytes must be defined in the target configuration before implementation
is finalized. It is not a permanent wire constant.

No partial frame occupies `cLunaNet`'s RX working packet.

---

## 5. Cyclic processing

Transport devices are not independent scheduler entries.

```text
Luna 1-kHz FastTrack
    -> DeSAB stack/network manager
        -> cLunaNet
            -> active cDeSAB_UART_Device instances
```

One bounded device-processing call advances both directions:

### RX

1. drain an explicitly bounded number of available `cUART` RX bytes;
2. advance the persistent transport parser;
3. retain an incomplete frame inside the transport;
4. deliver a complete decoded byte sequence to the packet layer;
5. synchronously hand a validated packet to `cLunaNet`.

### TX

1. inspect available `cUART` TX capacity;
2. request canonical bytes from the packet-layer serializer;
3. apply transport masking/framing incrementally;
4. enqueue only as many bytes as fit;
5. preserve encoder position for the next cycle;
6. report final physical completion before releasing the borrowed packet.

A tick boundary has no wire meaning. Parser and encoder state persist across
ticks.

> **TODO(LunaPLC):** Configure and enforce maximum UART bytes/frames processed per
device and tick. The initial approximately 100-kbaud link and substantially
faster MCU provide margin; faster links or many devices require explicit WCET
accounting.

---

## 6. UART transport markers

The current markers are:

```text
A5 A1    START
A5 A5    escaped literal A5
A5 AA    END
A5 A0    ABORT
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

The original packet bytes requiring special transport handling are:

```text
A5
AA
55
0F
```

`A5` uses the existing escaped-literal sequence `A5 A5`. The three additional
escape-code assignments for original `AA`, `55` and `0F` remain deliberately
open and must not be invented by implementation code.

> **TODO(LunaPLC):** Assign canonical, non-conflicting escape codes for original
AA, 55 and 0F before independent endpoints rely on interoperability. Current
development can update both ends together; deployed endpoints make later code
changes compatibility-breaking.

---

## 8. Frame-size and resynchronization errors

An active frame that grows beyond the configured maximum without a valid END is
a malformed transport stream:

```text
discard frame
increment frame_error
enter discard/wait-for-START state
resynchronize on the next START
```

This is not automatically a local realtime FATAL because no required local
byte-consumption deadline has necessarily been missed.

A complete CRC-valid packet that exceeds the configured shared SPS packet size
is different: a known peer is using incompatible firmware/project
configuration. The packet layer reports that fatal configuration error.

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
transport bytes is always FATAL. It means Luna failed to consume the deliberately
low-bandwidth configured input within its realtime contract.

### Broken/stuck line and severe hardware failure

The transport records/reports the condition through the central Luna error
policy. Current runtime has no hotplug/disconnect recovery. Machine-specific
escalation is project policy.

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
