# DeSAB Packet and Protocol Architecture

Status: design reference  
Scope: canonical DeSAB packet structure, protocol layering, protocol/version handling, transport integrity, and security roadmap.

This document describes the **logical DeSAB packet**. Transport framing such as DeSAB-UART is deliberately treated separately.

## 1. Design goals

DeSAB is a small, resource-bounded, multi-hop communication system for embedded PLC networks.

DeSAB is deliberately **not** a hard real-time fieldbus. Time-critical control must remain local to the Luna node that owns the physical hardware.

The packet format should remain:

- transport-independent
- easy to parse on small MCUs
- bounded in memory use
- suitable for fixed packet pools
- forwardable without payload interpretation
- extensible without frequent incompatible header changes
- usable on point-to-point links and addressed transports
- suitable for later authentication and encryption

DeSAB routing, transport-native addressing, and application protocols are separate layers.

## 2. Core invariants

These rules are architectural invariants.

1. **The raw DeSAB packet contains only DeSAB information.**  
   Ethernet/IP addresses, fieldbus addresses, Modbus unit IDs, EtherCAT addressing, I2C addresses, VLANs, physical interfaces, or other transport-native data do not belong in the DeSAB packet.

2. **Logical routing belongs to the DeSAB router.**  
   The router evaluates the final logical DeSAB destination and selects the best local route / transport. Generic DeSAB routing does not require an explicit logical next-hop identity.

3. **Transport endpoint resolution belongs to the transport.**  
   If the selected transport requires native addressing, it resolves the final DeSAB destination into whatever transport-local endpoint or configuration is required. This state remains outside the raw DeSAB packet and outside the generic DeSAB routing model.

4. **Routers must not need to interpret application payloads.**  
   A router validates the DeSAB packet, evaluates DeSAB routing information, and forwards it.

5. **Packet memory is bounded.**  
   Packets come from fixed packet pools. Payload copying and dynamic allocation should be avoided.

6. **CRC is transport-integrity protection, not authentication.**  
   Cryptographic authenticity and confidentiality are separate concerns.

## 3. Logical endpoint model

A DeSAB application endpoint is conceptually:

```text
DeSAB address : DeSAB port
```

Address and port form one logical endpoint identity.

Ports are 16-bit values.

The exact address type is defined by the DeSAB address type used by the implementation and must be kept consistent across the protocol. Do not infer or change its width from this document alone.

The router works only with these logical DeSAB endpoints.

## 4. Canonical packet structure

All normal DeSAB protocols use the same canonical packet envelope.

Conceptually:

```text
+-----------------------------+
| DeSAB routing/header data   |
+-----------------------------+
| Protocol + version          |
+-----------------------------+
| Payload length              |
+-----------------------------+
| Protocol payload            |
+-----------------------------+
| Integrity field / CRC       |
+-----------------------------+
```

The exact C/C++ structure may differ from the wire representation. Do not assume compiler structure packing is the wire format.

### 4.1 Routing/header data

The canonical header carries the information required for DeSAB routing.

It includes at least:

- source logical endpoint
- destination logical endpoint
- metric / hop counter
- protocol identification
- payload length

The final byte order and exact serialized field order must be defined explicitly in the packet serialization implementation. They must not depend on host endianness or compiler ABI.

### 4.2 Source and destination

Source and destination identify logical DeSAB endpoints.

Conceptually:

```text
source      = address:port
destination = address:port
```

Transport-native endpoint information is never serialized here.

### 4.3 Metric / hop counter

The packet contains an 8-bit metric/hop field.

Each forwarding hop increments it.

Purposes include:

- recording forwarding cost / hop progression
- providing input to discovery or route-quality evaluation
- loop detection
- limiting pathological forwarding behavior
- diagnostics

The field does not encode a path and does not identify intermediate nodes.

The field must be handled by the router or routing/system protocols, not ordinary application protocols.

### 4.4 Protocol and version

Protocol identification and protocol versioning share a compact representation.

Current design direction:

- one compact protocol/version byte for common versions
- the high bit indicates that an additional extended version byte follows
- protocol IDs and versions should be represented in code using explicit enums
- protocol versions should advance monotonically

The goal is to avoid exhausting protocol identifiers merely because a protocol evolves.

The exact bit allocation within the compact byte must be treated as part of the wire-format specification once finalized.

Do not silently reinterpret unused bits in an existing protocol/version byte.

### 4.5 Payload length

Payload length is 16-bit.

Reasons:

- packets larger than the common 64-byte embedded payload remain representable
- future transports may support larger frames
- approximately 300-byte application payloads should not require artificial multi-frame handling solely because of an 8-bit length field

Individual devices and transports may still enforce smaller configured maximum payload sizes.

A receiver must reject packets larger than its supported maximum rather than allocating memory dynamically.

## 5. Payload

The payload belongs to the selected higher-level protocol.

The DeSAB router must normally treat it as opaque data.

Examples of higher-level payloads include:

- PLC/application messages
- device discovery or management data
- acknowledgements and errors
- sensor/value transfer
- firmware-update chunks
- future encrypted payload containers

Protocol-specific structure belongs in protocol documentation or protocol-specific headers, not in the generic router.

## 6. Packet integrity

### 6.1 CRC policy

CRC protects against accidental transmission corruption.

Design direction:

- legacy 8-bit targets may use the historic CRC16 implementation
- modern 32-bit targets should use CRC32 where practical
- CRC32 collision probability is sufficient for transport error detection in this system
- hardware or Zephyr CRC facilities may be used if they preserve the defined wire result

CRC is **not** a security feature.

It does not provide:

- authentication
- anti-replay protection
- confidentiality
- protection against deliberate modification

### 6.2 CRC validation

A malformed or CRC-invalid packet is discarded before application processing.

Where an acknowledgement/error response is meaningful and safe, the protocol may report a CRC-related error. The exact behavior depends on whether enough trusted header information remains to identify a valid response path.

## 7. ACK / NACK and protocol errors

DeSAB acknowledgements may report protocol-level or receiver-level errors.

Expected error conditions include at least:

- `PROTOCOL_NOT_SUPPORTED`
- `PAYLOAD_OVERSIZE`
- `TOO_FAST`
- `CRC_ERROR`

The exact numeric values belong in the canonical protocol enum definitions.

Do not overload transport failure codes with application/protocol errors.

## 8. Packet lifecycle and ownership

Packets are allocated from bounded pools.

A typical lifecycle is conceptually:

```text
free
  -> creating
  -> pending send
  -> awaiting ACK
  -> awaiting processing
  -> blocked / in processing
  -> free
```

Not every protocol must use every state.

Important rules:

- ownership must always be explicit
- payload data should normally remain in the packet buffer
- avoid copies merely to simplify ownership
- a consumer must not retain a packet after returning ownership to the pool
- resource exhaustion is a normal bounded-system condition and must be handled explicitly

The exact state enum and transitions are defined by the implementation.

## 9. Multi-frame payloads

Multi-frame transport should be avoided when a normal DeSAB packet can carry the data.

For protocols that genuinely require logical fragmentation, the payload may carry a small fragmentation header such as:

```text
Frame-ID : 16 bit
PartNr   : 8 bit
Count    : 8 bit
```

Fragmentation belongs to the higher-level protocol, not to the DeSAB routing header.

Firmware update is expected to use normal bounded chunks with acknowledgement rather than one large implicit stream.

A current design direction is approximately 128-byte firmware chunks, subject to the configured packet payload size.

## 10. DeSAB-UART framing

UART framing is a transport encoding and is **not part of the canonical DeSAB packet**.

Current DeSAB-UART framing:

```text
Start  : A5 A1
Escape : A5 A5
End    : A5 AA
Abort  : A5 A0
```

Other data bytes are encoded/masked according to the DeSAB-UART transport rules.

A different transport may carry the exact same logical DeSAB packet with completely different framing.

The generic DeSAB packet and router must not depend on UART framing.

## 11. Addressed transports

Point-to-point links can often deliver a packet simply by selecting the physical interface.

Addressed transports require an additional transport-local resolution step.

Example:

```text
DeSAB packet:
    final destination = D
            |
            v
DeSAB router:
    D -> Ethernet0
            |
            v
Ethernet0:
    resolve D to native endpoint / session
            |
            v
Ethernet/IP delivery
```

The DeSAB router does not need to know the native endpoint and does not need to identify an intermediate DeSAB next hop.

The selected transport may maintain its own endpoint table, resolver, cached address, hostname/service mapping, connection state, or equivalent native delivery information.

A transport-local entry for destination D does not imply that the native endpoint is D itself. The native endpoint may be another Luna router that can continue forwarding the unchanged DeSAB packet toward D.

This information remains transport-local.

The generic DeSAB packet format and routing logic must not depend on how a particular transport performs native endpoint resolution.

For the complete routing model, see `network-topology.md`.

## 12. Protocol ideas

DeSAB is an envelope for multiple higher-level protocols.

The following protocol families are expected or considered.

### 12.1 System / discovery

Used for network admission, topology discovery, routing knowledge, and device-management functions.

Example startup concept:

```text
"HELLO, I'm New"
```

A new device initially has no normal network identity and communicates through its bootstrap/uplink path toward the configured Luna master.

The configured master is responsible for admission and address assignment.

Discovery behavior must remain separate from application payload protocols.

### 12.2 Route knowledge and discovery

Local routing tables may be incomplete.

If a destination is unknown or a stored route has become invalid, nodes may exchange routing/discovery information equivalent to:

```text
WHO_HAS(destination)
I_HAVE_ROUTE(destination)
```

A successful discovery teaches a node which of its own local routes / transports currently provides a usable path toward the final destination.

The discovered route does not encode the complete path and does not require identification of intermediate DeSAB nodes.

Every admitted node must retain a valid route to the configured master. If local discovery cannot resolve a known destination, the node may request routing assistance from the master.

Local route knowledge is operational forwarding state. The authoritative complete technical plant topology belongs to the configured master.

Detailed routing behavior belongs in `network-topology.md`.

### 12.3 Application data

Normal PLC and device application traffic uses protocol-specific payload definitions above the DeSAB envelope.

The application protocol should operate on logical Luna/DeSAB identities and must not know which physical transport is used.

Luna application protocols should normally communicate **physical or process-level meaning**, not native hardware representations.

Prefer concepts such as:

```text
temperature
mass
pressure
velocity
flow
position
state
```

over transport- or device-specific details such as:

```text
Modbus registers
CAN identifiers
ADC counts
IP addresses
bus addresses
```

Translation into a native third-party protocol or hardware representation belongs to the Luna node that owns the physical interface.

### 12.4 Firmware update

Firmware distribution should use bounded application-level chunks.

Design direction:

- approximately 128-byte chunks where supported
- acknowledgement per chunk
- sequential distribution controlled by the master PLC
- visible update progress
- deterministic recovery behavior

DeSAB firmware update is intended for controlled field updates, not high-speed development flashing.

### 12.5 Broadcast

Broadcast packets may receive special routing/queue priority.

Current design direction:

- broadcasts are high priority
- routers enqueue them ahead of ordinary traffic
- forwarding should complete promptly and with bounded resource use
- an engineering target on suitable current links is roughly <= 5 ms where physically possible

This is a performance target, **not a hard real-time guarantee**.

Application correctness must never depend on a guaranteed DeSAB broadcast latency.

Transport-specific limitations may make this target impossible; such transports must not silently pretend to provide deterministic real-time behavior.

## 13. Security roadmap

Security is intentionally layered above the basic transport-integrity CRC.

A future encrypted/authenticated protocol family is expected, tentatively referred to as:

```text
DeSAB_ENC 1.x
```

This name is provisional unless defined elsewhere in the source tree.

### 13.1 Headers remain routable

Routers must be able to route packets without possessing application decryption keys.

Therefore the DeSAB routing header remains available to routers.

Encryption applies to the protocol payload or to a defined encrypted payload container.

Do not encrypt transport/routing information that intermediate routers require to forward the packet.

### 13.2 Trust model

Current architectural direction:

- the configured Luna master acts as the system trust anchor and admission controller
- the master role is configuration-defined and is not tied to one special hardware class
- devices receive or establish per-device keys during commissioning
- commissioning/key exchange may use a stronger secure channel such as TLS where available
- normal DeSAB routers may remain crypto-agnostic
- higher-level Luna management can enforce device trust, placement and authorization

Exact key exchange and provisioning are not yet part of the canonical DeSAB packet specification.

### 13.3 Authentication before confidentiality

Encrypted data without authentication is insufficient.

Future security must consider at least:

- message authenticity
- integrity against intentional modification
- replay protection
- key identity / key version
- nonce or sequence handling
- key rotation
- commissioning and revocation

Do not reuse the CRC field as a cryptographic authentication field.

### 13.4 Broadcast security

Broadcast confidentiality and authenticity have different requirements.

Some broadcasts may need to remain readable by all participants while still proving that they originate from a trusted sender.

A possible future model is:

```text
clear payload + cryptographic signature/authentication
```

rather than mandatory encryption.

The exact signature mechanism is intentionally not fixed yet.

### 13.5 Router security boundary

A basic router should normally be able to forward secured DeSAB payloads without decrypting them.

Trust enforcement may be performed by a higher-level Luna manager that:

- authenticates devices
- signs/verifies protected messages
- tracks trusted peers/routes
- informs routing policy where necessary

This separation avoids making every forwarding node a mandatory cryptographic endpoint.

### 13.6 Route discovery is not route authorization

Reachability and authorization are separate.

A successfully discovered route means only that a device or destination is reachable through that route.

For local field topology, the expected physical attachment may also be part of the security/configuration model.

Example:

```text
known device
expected: SPS3 / Bus3
found:    SPS3 / Bus7
```

The system may classify this as a placement mismatch even though communication succeeds and the hardware identity is known.

Discovery answers:

```text
Where is the device reachable?
```

Security/configuration answers:

```text
Is this device allowed to occupy that physical position?
```

Placement protection is primarily meaningful on direct or tightly controlled local field connections. Shared backbone routing changes, such as normal Ethernet path changes, are not automatically placement violations.

See `network-topology.md` for the topology and commissioning model.

## 14. Parsing rules

Implementations should follow these principles:

- validate lengths before accessing optional fields
- reject malformed protocol/version encodings
- reject unsupported payload sizes deterministically
- never trust serialized data to fit native C/C++ structures
- avoid unaligned pointer casts to packet buffers
- parse explicit serialized fields
- keep parsing bounded
- do not allocate based on untrusted length fields

## 15. What is intentionally not fixed here

The following details must be taken from the canonical implementation or a future dedicated wire-format specification:

- exact serialized byte order
- exact serialized field order
- exact DeSAB address width
- numeric protocol IDs
- numeric ACK/NACK error codes
- final compact protocol/version bit allocation
- final CRC polynomial/initial/final parameters
- exact cryptographic algorithms
- key provisioning format
- replay-protection format

If code and this document disagree on one of these unresolved details, do not guess. Identify the inconsistency and resolve it explicitly.

## 16. Guidance for code changes

When modifying DeSAB packet code:

1. Preserve the distinction between final logical DeSAB destinations, local route selection, and transport-native endpoint resolution.
2. Do not introduce a generic logical next-hop field or source-route assumption unless the architecture is deliberately revised.
3. Preserve bounded packet ownership and memory behavior.
4. Keep payload protocols independent from router internals.
5. Keep UART or other transport framing outside the canonical packet.
6. Do not make application correctness depend on hard real-time DeSAB latency.
7. Treat wire-format changes as compatibility-sensitive changes.
8. Update this document when a previously open wire-format decision becomes canonical.
