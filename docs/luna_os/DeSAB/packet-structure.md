# DeSAB Packet Structure and Wire Representation

Status: canonical packet-layer guideline
Scope: transport-independent DeSAB packet, serialization, CRC, flags,
`package_id`, ACK/NACK representation and local packet state.

Transport framing and UART masking are defined exclusively in
[UART Transport](uart-transport.md). Packet ownership and pools are defined in
[Stack and Network Architecture](stack-architecture.md).

---

## 1. Packet-layer boundary

`cPackage` represents one complete transport-independent DeSAB packet:

```text
DeSAB header
+ payload
+ CRC32C trailer
```

It owns knowledge of:

- header fields and their wire encoding;
- payload storage and bounds;
- canonical byte order and serialization;
- CRC generation and validation;
- packet-local lifecycle/transaction metadata.

It does not own or interpret:

- UART START/END/ABORT markers;
- UART masking or escape sequences;
- transport-native addressing;
- route selection;
- service payload semantics;
- application safety policy.

Native C++ object layout is never the wire representation. Serialization and
deserialization are explicit and bounded.

---

## 2. Current canonical base header

The current DeSAB 1.0 base header is 19 bytes:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | protocol |
| 1 | 1 | flags |
| 2 | 4 | destination NetID |
| 6 | 2 | destination port |
| 8 | 4 | source NetID |
| 12 | 2 | source port |
| 14 | 2 | package_id |
| 16 | 1 | hop_count |
| 17 | 2 | payload_length |

All multi-byte header fields use little-endian wire order.

Current field widths are:

- NetID/address: 32 bit;
- port: 16 bit;
- `package_id`: 16 bit;
- `hop_count`: 8 bit;
- `payload_length`: 16 bit.

The current standard protocol ID is `0x01` for DeSAB 1.0. Address zero is
unassigned/reserved. `0xFFFFFFFF` remains the reserved broadcast address even
though broadcast processing is not implemented in the first static version.

---

## 3. Flags

The current wire-visible flag allocation is:

| Bit | Meaning |
|---:|---|
| 0 | ACK requested |
| 1 | multiframe payload |
| 2 | broadcast |
| 3 | ACK response |
| 4 | NACK response |
| 5 | system message |
| 6 | internal DeSAB bus message |
| 7 | reserved |

Unsupported first-version features retain their assigned wire bits but must be
rejected or discarded according to protocol policy. Their presence does not
mean the corresponding feature is implemented.

---

## 4. Payload capacity

`payload_length` is a wire field. The locally supported maximum is a bounded
MCU/project configuration value supplied through the authoritative
configuration boundary.

For the first test configuration:

```text
maximum payload = 40 bytes
```

The current maximum raw packet size is therefore:

```text
19-byte header + 40-byte payload + 4-byte CRC = 63 bytes
```

The UART-encoded maximum is transport-specific and must not be represented as
`cPackage` payload capacity.

---

## 5. CRC32C

CRC is entirely packet-layer responsibility.

The canonical current implementation uses CRC32C/Castagnoli over:

```text
complete serialized base header + payload
```

The four-byte CRC is appended little endian. The algorithm corresponds to:

- polynomial `0x1EDC6F41` (reflected form `0x82F63B78`);
- initial value `0xFFFFFFFF`;
- reflected input/output processing;
- final XOR `0xFFFFFFFF`.

The implementation boundary is `nsCommon::crc32c`, currently backed by
Zephyr's `crc32_c(0, data, size, true, true)`.

CRC provides accidental corruption detection, not authenticity,
confidentiality or replay protection.

A CRC-invalid packet is entirely untrusted, including its decoded header:

```text
CRC invalid
    -> increment CRC diagnostics
    -> silently discard
    -> no ACK
    -> no NACK
```

The packet layer may attribute the error to supplied local ingress-device
metadata, but the transport never calculates or validates CRC itself.

---

## 6. Serialization API

The packet layer must support both:

- bounded complete-buffer serialization/deserialization for tests and suitable
  transports;
- an incremental serializer/cursor for transports that stream bytes without a
  second complete encoded-frame copy.

The incremental packet serializer:

- emits canonical header bytes in order;
- emits payload bytes;
- calculates CRC inside the packet layer;
- emits the CRC trailer;
- has bounded explicit state;
- knows nothing about UART masking or framing.

`cDeSAB_UART_Device` consumes this canonical byte stream and applies only its
transport encoding.

On RX, a transport provides one complete decoded raw packet byte sequence to
the packet layer. The packet layer validates size, CRC, protocol and configured
payload capacity before the packet may be routed or delivered.

---

## 7. Oversized and malformed input

An incomplete or malformed transport frame is not a `cPackage`; its handling
belongs to the transport.

If a complete packet has a trustworthy CRC but its payload exceeds the shared
static SPS configuration, a known peer is running incompatible firmware or
project data. This is a fatal configuration/system error and must not be hidden
by truncation.

If the packet cannot be completely reconstructed and CRC-validated, its header
cannot be trusted for a NACK. It is discarded as malformed/corrupt input.

---

## 8. `package_id`

`package_id` identifies one packet transaction for:

- ACK/NACK correlation;
- bounded retry;
- timeout processing;
- future duplicate detection.

An ACK/NACK response refers to the received packet's `package_id`. A ReplyToken
copies this value so the original RX packet need not remain alive.

The exact allocation policy, wraparound handling and correlation tuple remain
protocol implementation details that must be fixed before interoperable
ACK/retry deployment.

> **TODO(LunaPLC):** Define package_id allocation, wraparound protection and the
complete ACK correlation key. The first point-to-point test has low bounded
concurrency; more peers, longer timeouts or higher throughput require an
explicit collision-safe rule.

---

## 9. ACK and NACK wire semantics

ACK means:

> The destination service accepted the packet into service-owned receive
> storage.

It does not confirm semantic payload validation or application processing.

An ACK/NACK response uses the ReplyToken-derived reverse endpoint information
and the original `package_id`. A NACK carries a protocol reason. NACK and
timeout are distinct: NACK is an explicit remote response; timeout is absence
of a matching response.

The following conditions require distinct protocol meanings where applicable:

- unsupported protocol;
- payload/configuration incompatibility;
- service input `BUFFER_OVERFLOW`;
- closed/unregistered destination port (`FIREWALL_REJECTED`);
- other explicitly defined receiver rejection.

CRC failure is not a NACK reason in the current design because the untrusted
header is not used for a response.

The exact NACK numeric assignments and final ACK/NACK payload encoding are
still consciously open compatibility-sensitive values. Existing temporary
enum values must not become canonical merely because they exist in code.

> **TODO(LunaPLC):** Canonically assign ACK/NACK payload encoding and NACK reason
numbers before two independently built implementations depend on them. The
current development endpoints can be updated together; deployed mixed-version
interoperability makes later reassignment unsafe.

---

## 10. Local metadata

Local packet metadata is never serialized. It may include:

- packet lifecycle state;
- transaction timeout/retry state;
- result/diagnostic state;
- non-owning ingress-device reference for an RX packet;
- compact ReplyToken data after a service-owned content copy, if that concrete
  representation is chosen.

Ingress-device metadata identifies where a packet entered the local node. It is
not a route, not the selected TX device and is never transmitted.

Copying packet content must not accidentally duplicate packet-pool ownership
state. The API must distinguish content copy from native C++ object copying.

---

## 11. Ownership boundary

Packet storage ownership is defined in
[Stack and Network Architecture](stack-architecture.md):

- `cLunaNet` owns one temporary RX working packet;
- the Service owns storage for accepted RX packet copies;
- `cLunaNet` owns its bounded central TX packet pool;
- a transport temporarily borrows an active TX packet and owns only encoder
  state;
- no runtime path allocates an unbounded packet or queue.

---

## 12. Idempotent application semantics

The current packet/transaction model permits retry duplicates. Application
protocols must therefore follow the idempotent-state rule defined canonically
in [Protocol Behaviour](protocols.md). `cPackage` does not provide exactly-once
semantics.

---

## 13. Deferred packet/protocol features

The header retains reserved bits for multiframe, broadcast and future system
protocols. Their behaviour and concrete TODOs are defined canonically in
[Protocol Behaviour](protocols.md) and
[Network Topology](network-topology.md); this packet document does not invent
wire fields for features that are not yet specified.

---

## 14. Packet invariants

1. The raw packet is transport-independent.
2. Source and destination are final logical endpoints inside one network.
3. Transport-native addresses and UART framing are outside `cPackage`.
4. Native C++ layout is never copied directly to the wire.
5. CRC is generated and validated only by the packet layer.
6. CRC-invalid packets produce neither ACK nor NACK.
7. `package_id` is copied into ReplyToken state for responses.
8. Local metadata is never serialized.
9. Local payload capacity is bounded by one authoritative configuration source.
10. Packet storage and transport queues remain bounded.
11. Unsupported future flags do not imply implemented behaviour.
12. Current application-visible DeSAB operations are idempotent assignments.
