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
- bounded packet-local content/serialization state.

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

The normal DeSAB 1.0 application-packet profile is a strict whitelist:

```text
protocol     = 0x01
ACK          = 0
NACK         = 0
request_ack  = 0 or 1
multiframe   = 0
broadcast    = 0
system       = 0
bus          = 0
reserved     = 0
```

Reserved and unimplemented flags are not ignored. A CRC-valid packet from a
known peer that violates this profile is discarded without ACK or NACK,
increments profile-error diagnostics and raises a local Luna ERROR identifying
an unsupported/incompatible DeSAB profile. This is a static firmware/project
compatibility error, not a condition for protocol negotiation or retry repair.

ACK and NACK packets are separate control-packet forms with the exact whitelist
defined in section 10.

---

## 4. Payload capacity

`payload_length` is a wire field. The locally supported maximum is supplied by
the authoritative `mcu_parameter.h` boundary defined in
[Stack and Network Architecture](stack-architecture.md).

For the current LunaPLC version:

```text
MAX_DESAB_PAYLOAD = 40 bytes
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

The implementation boundary is the platform-independent incremental
`nsCommon::cCrc32c` primitive. `cPackage` is its only DeSAB owner: complete and
cursor serialization use the same primitive and the UART transport has no CRC
API or state.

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
the packet layer. The packet layer first validates structural size, CRC and the
configured payload bound without using untrusted header values for a response.
After CRC trust, local-destination/known-peer lookup precedes the V1
protocol/flag and hop-count admission defined below. No packet is delivered to
a service until every stage succeeds.

---

## 7. Oversized and malformed input

An incomplete or malformed transport frame is not a `cPackage`; its handling
belongs to the transport.

An incoming UART transport frame that exceeds the configured frame capacity is
discarded and resynchronized by the transport before a `cPackage` is produced.
The transport increments oversize/frame diagnostics and raises a Luna WARNING.
It does not allocate a larger diagnostic buffer merely to reconstruct and
CRC-check the oversized data.

This is distinct from loss of locally accepted bytes because a UART FIFO,
`cUART` ring or transport ring overflowed. Such local byte loss violates the
configured realtime invariant and is FATAL.

If the packet cannot be completely reconstructed and CRC-validated, its header
cannot be trusted for a NACK. It is discarded as malformed/corrupt input.

---

## 8. `package_id`

`package_id` identifies one packet transaction for:

- ACK/NACK correlation;
- bounded retry;
- timeout processing;
- future duplicate detection.

Each `cLunaNet` assigns 16-bit package IDs continuously and cyclically. It does
not maintain a free-ID set and does not search for unused IDs. Retries of one
transaction retain the same ID; a later application reply is a new transaction
and receives a new ID.

ACK/NACK correlation uses at least:

```text
owning cLunaNet/domain + remote peer + package_id
```

The reversed source/destination endpoints and ports may additionally be
validated defensively. A ReplyToken copies the received ID so the RX working
packet need not remain alive.

The current configuration must satisfy this invariant:

> No acknowledged transaction remains open long enough for one complete
> 16-bit package-ID wrap to collide with it.

For version 1, the ACK timeout is at most 1000 ms. This simple rule is
sufficient for the current bounded rates and transaction count.

> **TODO(LunaPLC):** Change `package_id` to 32 bit if future rates or transaction
lifetimes can no longer guarantee the wrap invariant. Prefer the wider wire
field over introducing complex free-ID/recycling management.

---

## 9. Hop-count semantics

Every normal DeSAB packet is checked against the global configured hop-count
limit from `mcu_parameter.h`:

```text
hop_count < configured limit
    -> packet may continue through receive admission

hop_count >= configured limit
    -> discard
    -> increment hop-limit diagnostics
    -> report the configured Luna error
    -> no ACK or NACK
```

Locally originated packets start with `hop_count = 0`. The current static
topology does not forward packets and therefore does not modify hop count on
local receive.

> **TODO(LunaPLC):** When forwarding is introduced, the forwarding path must
increment hop count before forwarding and recheck the global limit. Forwarding
also requires the route, loop-prevention and duplicate rules referenced in
[Network Topology](network-topology.md); the receive-side guard exists now so it
cannot be bypassed by a later forwarding implementation.

---

## 10. ACK and NACK wire semantics

ACK means:

> The destination service accepted the packet into service-owned receive
> storage.

It does not confirm semantic payload validation or application processing.

An ACK is encoded as:

```text
protocol        = 0x01
package_id      = received package_id
source/destination NetIDs and ports = reversed received endpoints
ACK             = 1
NACK            = 0
request_ack     = 0
all other flags = 0
hop_count       = 0
payload length  = 0
```

A NACK is encoded as:

```text
protocol        = 0x01
package_id      = received package_id
source/destination NetIDs and ports = reversed received endpoints
ACK             = 0
NACK            = 1
request_ack     = 0
all other flags = 0
hop_count       = 0
payload length  = 1
payload[0]      = canonical NACK reason
```

The canonical reason table is:

| Value | Reason |
|---:|---|
| `0x00` | `UNDEFINED / INVALID` |
| `0x01` | `PROTOCOL_NOT_SUPPORTED` |
| `0x02` | `PAYLOAD_OR_CONFIG_INCOMPATIBLE` |
| `0x03` | `FIREWALL_REJECTED` |
| `0x04` | `BUFFER_OVERFLOW` |

`CRC_ERROR` is not a NACK reason. A CRC-invalid packet has no trustworthy
response endpoint.

An unknown but one-byte NACK reason still means that delivery was rejected. It
closes a matching transaction, increments NACK diagnostics, raises a Luna
WARNING, records the reason as unknown and is not automatically retried. The
local implementation must not emit `UNDEFINED / INVALID` as a rejection reason.

`PROTOCOL_NOT_SUPPORTED` may be emitted only for an explicitly defined case in
which the common packet envelope remains trustworthy even though the requested
protocol is unsupported. An arbitrary unknown protocol value does not by itself
authorize interpreting its flags or sending a response.

Only the forms above are valid control packets. The following are malformed:

- ACK and NACK both set;
- ACK/NACK combined with `request_ack`, broadcast, multiframe, system, bus or
  any reserved/unknown flag;
- ACK with payload;
- NACK without exactly one payload byte;
- either control packet with nonzero `hop_count` or a protocol other than
  `0x01`.

Malformed control packets are discarded, counted and never answered. When the
packet is CRC-valid and belongs to a known peer, its contradictory V1 profile
also raises the local unsupported-profile ERROR. A well-formed response for
which no matching transaction exists is instead an unexpected/late response;
it is counted and discarded without a reply.

---

## 11. Local metadata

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

## 12. Ownership boundary

Packet storage ownership is defined in
[Stack and Network Architecture](stack-architecture.md):

- `cLunaNet` owns one temporary RX working packet;
- the Service owns storage for accepted RX packet copies;
- `cLunaNet` owns its bounded central TX packet pool;
- a transport temporarily borrows an active TX packet and owns only encoder
  state;
- no runtime path allocates an unbounded packet or queue.

---

## 13. Idempotent application semantics

The current packet/transaction model permits retry duplicates. Application
protocols must therefore follow the idempotent-state rule defined canonically
in [Protocol Behaviour](protocols.md). `cPackage` does not provide exactly-once
semantics.

---

## 14. Deferred packet/protocol features

The header retains reserved bits for multiframe, broadcast and future system
protocols. Their behaviour and concrete TODOs are defined canonically in
[Protocol Behaviour](protocols.md) and
[Network Topology](network-topology.md); this packet document does not invent
wire fields for features that are not yet specified.

---

## 15. Packet invariants

1. The raw packet is transport-independent.
2. Source and destination are final logical endpoints inside one network.
3. Transport-native addresses and UART framing are outside `cPackage`.
4. Native C++ layout is never copied directly to the wire.
5. CRC is generated and validated only by the packet layer.
6. CRC-invalid packets produce neither ACK nor NACK.
7. `package_id` is assigned by `cLunaNet`; retries retain it and responses copy
   the received value.
8. Local metadata is never serialized.
9. Local payload capacity is bounded by one authoritative configuration source.
10. Packet storage and transport queues remain bounded.
11. Unsupported/reserved V1 flags are rejected as a local profile ERROR and
    never ignored or answered.
12. Hop-count admission is enforced even though forwarding is not implemented.
13. ACK/NACK use only their canonical whitelist forms and never request ACK.
14. Current application-visible DeSAB operations are idempotent assignments.
