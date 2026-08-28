# LunaPLC DeSAB Stack and Network Architecture

Status: canonical design guideline
Scope: Luna-side DeSAB ownership, setup, network domains, peers, routes,
services, packet resources, cyclic processing and network diagnostics.

Related documents:

- [Packet Structure](packet-structure.md) defines the transport-independent
  packet and wire representation.
- [Protocol Behaviour](protocols.md) defines DeSAB protocol behaviour.
- [Network Topology](network-topology.md) defines domain isolation and the
  deliberately static first topology.
- [UART Transport](uart-transport.md) defines the UART transport.
- [Namespace Architecture](../namespace/namespace-architecture.md) defines
  `/net` publication and subpath delegation.
- [Error Handling](../error-handling.md) defines system-wide error severity and
  fail-safe behaviour.
- [System Diagnostics](../system-diagnostics.md) defines the common diagnostics
  model.

This document describes the current target architecture.

---

## 1. Current implementation scope

The first productive DeSAB network is deliberately static:

- all network domains are created during setup;
- every local participant ID is configured during setup;
- all expected peers are registered during setup;
- every route is an explicit direct `destination NetID -> transport device`
  mapping;
- service bindings are fixed `port -> receive service` mappings;
- no runtime peer registration or topology mutation occurs;
- no master, discovery, dynamic address assignment, multi-hop forwarding,
  alternative routes, broadcast processing or runtime security negotiation is
  implemented.

DeSAB coordinates Luna nodes. It is never a hard-real-time dependency for the
local control loop owning physical hardware.

---

## 2. Core class and ownership model

`cLunaNet` is the central runtime representation of exactly one DeSAB network
domain.

```text
cLuna
└── DeSAB stack / network manager
    ├── cLunaNet "hauptnetz"
    │   ├── local NetID
    │   ├── PeerRecords and AddressTokens
    │   ├── static routes
    │   ├── static service bindings
    │   ├── owned transport devices
    │   ├── one RX working cPackage
    │   ├── one bounded central TX cPackage pool
    │   ├── ACK/NACK/retry transaction state
    │   └── diagnostics
    └── cLunaNet "service"
        └── independent domain state
```

The central stack/network manager:

- is owned by `cLuna`;
- creates and owns `cLunaNet` instances;
- owns copied domain names and the default-domain alias;
- exposes setup-time domain registration and name resolution;
- dispatches the 1-kHz network processing call to its armed/online networks;
- does not select domain-local routes.

`cLunaNet` owns all state that exists only inside one domain. It may use narrow
private helper types for route lookup, service dispatch or transactions, but
there is no parallel public Router or Manager layer. There is one canonical
send path and one canonical service-binding table.

---

## 3. Hardware and transport ownership

```text
Zephyr
    owns low-level struct device instances

Luna Device Registry
    owns Luna hardware representations such as cUART

cLunaNet
    owns DeSAB transport devices such as cDeSAB_UART_Device

cDeSAB_UART_Device
    holds a non-owning booked reference to cUART
```

Namespace leaves own none of these objects.

A transport device belongs to exactly one `cLunaNet`. The relationship is
created during setup and remains stable for the complete RUN phase. The
canonical physical hardware identity is preserved; physical UART7 must not be
renumbered to a cosmetic logical UART0.

---

## 4. Namespace integration

The public network path is:

```text
/net/<network-name>
```

The global namespace contains one typed leaf at `/net` referring non-owningly
to the central DeSAB stack/network manager. The remaining subpath is delegated
to that object:

```text
full path: /net/hauptnetz
subpath:   /hauptnetz
```

The namespace remains unaware of DeSAB. Network names are copied into
Stack-owned bounded storage and remain available for runtime diagnostics.
String lookup is a setup and diagnostic operation, not the normal cyclic send
path.

The first successfully registered network becomes the default. Setup may
select another registered network as default before finalization. `default` is
only a name-resolution alias; an already resolved token never changes domain
because the alias changes.

---

## 5. Setup lifecycle

The network lifecycle is:

```text
CONFIGURING
    |
    | cLunaNet::up()
    v
ARMED
    |
    | Luna setup completed successfully
    | 1-kHz runtime starts
    v
ONLINE
```

`up()` means that the structural configuration of one network is complete. It
does not start communication in the middle of application setup.

While configuring, setup may:

- attach/book transport devices;
- register peers;
- add direct static routes;
- register service bindings;
- establish AddressTokens;
- configure bounded capacities;
- allocate long-lived resources with checked failure handling.

After `up()` the network rejects:

- new or removed transport devices;
- new or changed peers and routes;
- new service bindings;
- changes to pool/table capacities;
- any other structural allocation or topology mutation.

An intolerable setup error immediately enters the central Luna fatal/fail-safe
path and must prevent RUN. Each setup component currently decides whether its
failure is tolerable. A central setup report is future work.

> **TODO(LunaPLC):** Introduce a bounded cLunaSetupReport/BootLog that records setup
results and performs one final global operability decision. Immediate fatal
handling is sufficient today because setup is explicit C++ code; the report is
required when generated/script-driven setup needs aggregated diagnostics.

---

## 6. Bounded setup resources

All structural resources are bounded before RUN. Long-lived storage may be
allocated from the normal Luna setup heap if:

- the configured capacity is validated;
- capacity arithmetic is overflow-safe;
- allocation failure is checked;
- the object remains valid for the required runtime lifetime;
- no runtime path resizes or frees the structure.

The authoritative MCU/project configuration boundary is currently
`mcu_parameter.h`. It provides the local maximum DeSAB payload and the required
table, UART, transport and pool capacities. Service-private RX capacity remains
a property of the service.

For the first test configuration:

```text
maximum DeSAB payload = 40 bytes
```

Concrete remaining capacities and TX-pool formula tuning are configuration
values, not wire-protocol invariants.

---

## 7. Network and peer identity

`tLunaNetID` identifies one participant inside one `cLunaNet`. It is not a
numeric ID of the network itself. The initial representation may be a
lightweight type based on `uint32_t`.

The same numeric participant ID may exist in two independent networks without
identifying the same peer.

A `PeerRecord` represents stable logical peer identity inside one network:

```text
PeerRecord
├── copied bounded symbolic name
├── current tLunaNetID
├── owning cLunaNet context
└── communication/health state
```

Peer and route are separate facts:

```text
Peer  = who is the participant?
Route = through which configured transport is it reached?
```

Peer names are copied once per network and retained for diagnostics. Tokens for
different ports of the same peer reference the same PeerRecord instead of
duplicating the name.

Concrete project participant IDs and future global SPS node/label identifiers
belong in one shared project-data file, conceptually `cLunaProjectData`, used by
all MCUs of one SPS project. They are project data, not network-manager state.

---

## 8. Static routes

The first route representation is a bounded setup table:

```text
destination tLunaNetID -> cDeSAB transport device
```

Every route must be registered explicitly. A network must not infer a route
merely because it has only one transport device. Duplicate destinations,
unknown devices and routes added after `up()` are setup errors.

Incoming unicast is accepted for further processing only when its destination
is the local NetID. Broadcast and forwarding are not implemented. A source
NetID without a registered PeerRecord is silently discarded without creating
a ReplyToken, AddressToken or runtime registration.

---

## 9. AddressToken

An `AddressToken` is a small stable `cLunaNet`-owned handle to:

```text
PeerRecord + destination port
```

It:

- does not own the peer;
- does not duplicate the peer name;
- does not cache a transport route;
- exposes no internal mutable address to application code;
- remains valid for the configured runtime lifetime.

Tokens are created during setup only after the peer and required static network
configuration are complete. Discovery-related states such as `PENDING` are not
part of the static first implementation. Reachability, degraded operation and
device malfunction belong to the PeerRecord or network state, not to every
token.

---

## 10. Service bindings and receive contract

Each `cLunaNet` owns a bounded setup table:

```text
destination port -> non-owning receive-service pointer
```

Within one network a port may belong to at most one service. One service may
serve several ports and may be registered in several networks. Registration
metadata therefore belongs to the network binding table, not to intrusive
single-registration fields inside the service.

Bindings remain active after `up()`. Runtime unregister/disable is not
supported. A registered service must outlive every binding that references it.

The receive interface is synchronous and conceptually receives:

```cpp
receive(const cPackage& package, cDeSABReplyToken reply_token);
```

The concrete signature may provide a service-owned destination slot directly,
but must preserve these semantics:

- DeSAB owns only the temporary RX working package;
- the service supplies/owns persistent receive storage;
- acceptance requires copying the packet into that storage;
- success means storage acceptance, not semantic payload processing;
- the callback/recall must only trigger later bounded processing;
- no service may retain the RX working package pointer.

---

## 11. ReplyToken

`cDeSABReplyToken` is a compact value type for one received transaction. It is
distinct from a persistent AddressToken and contains only what is needed to
construct a response, including:

- responding network/peer or source NetID context;
- response destination port;
- required local/source port information;
- received `package_id`;
- small response-relevant flags/status.

The network creates the token during synchronous RX dispatch and passes it by
value. The local token may be discarded after the receive call. A service that
needs it later copies the value into its own storage. No ReplyToken heap or
runtime pool is required.

Automatic ACK/NACK generation consumes the token immediately in the synchronous
RX path.

---

## 12. RX ownership and processing

Each `cLunaNet` owns one reusable RX working `cPackage` because the current
1-kHz DeSAB processing context is single-threaded and non-reentrant.

```text
transport-owned partial frame
    |
    | complete decoded packet bytes
    v
cLunaNet RX working cPackage
    |
    +-- reject/discard
    |
    `-- copy to service-owned RX storage
            |
            `-- synchronous acceptance result

RX working cPackage immediately reusable
```

Partial transport frames never occupy the working packet. The network does not
retain received packets after synchronous processing and does not provide a
second hidden service queue.

If a normal service cannot accept a valid packet:

- it does not receive ownership;
- `NACK(BUFFER_OVERFLOW)` is generated when possible and requested;
- Luna emits a WARNING;
- service/project policy may escalate to ERROR or FATAL.

Failure of a critical system/emergency service to accept a packet is FATAL.
The fatal path never waits for successful NACK transmission.

---

## 13. Central TX packet pool

Each `cLunaNet` owns one bounded pool of complete TX `cPackage` objects. Services
and transport devices own no additional complete-packet queues.

The lifecycle is:

```text
FREE
  |
  | service obtains scoped reservation
  v
RESERVED
  |
  | service fills current state and commits
  v
QUEUED / TRANSMITTING / WAITING_FOR_ACK / RETRY
  |
  | final network outcome
  v
FREE
```

Reservation should use a move-only RAII handle. `commit()` transfers ownership
to `cLunaNet`; destruction without commit automatically returns the slot to
FREE. A forgotten or aborted packet construction must never leak capacity.

After commit the service receives no asynchronous completion callback and may
not access the slot. For state-oriented data, the payload is read/calculated
only after reservation so a later attempt transmits current rather than stale
state.

Normal application capacity and control capacity are distinguished. Reserved
control slots ensure ordinary traffic cannot consume all capacity required for
ACK/NACK. Exact pool sizing and reserve tuning remain configuration policy.

TX-pool exhaustion before reservation means that no packet is created. It is
diagnosed but is not automatically fatal; the requesting service decides
whether to retry later, skip a replaceable update, warn or escalate.

---

## 14. Send semantics, ACK and retry

The sole ordinary send path is:

```text
Service
    -> cLunaNet central TX pool
    -> static route lookup
    -> selected transport device
```

The transport temporarily references only the active network-owned TX slot.
The slot remains allocated until physical completion and, when requested,
through ACK/NACK, timeout and bounded retry handling.

Two send modes exist:

### Without ACK

Transmission is best effort. Loss is permitted and no later completion is
reported to the sending service.

### With ACK

`cLunaNet` must achieve acknowledged service acceptance or raise the defined
network/SPS error. Retry, NACK and timeout remain internal network
responsibilities and are not delegated back to the simple sender.

ACK means only that the destination service accepted the packet into its own
receive storage. It does not confirm semantic payload processing.

Every received NACK increments diagnostics and generates at least a Luna
WARNING. Further escalation depends on its reason and central network/project
policy. NACK and timeout remain diagnostically distinct.

Exact retry counts, timeout values and NACK wire assignments remain consciously
open configuration/protocol details.

---

## 15. Cyclic processing

The scheduler-visible hierarchy is:

```text
Luna 1-kHz FastTrack
    -> DeSAB stack / network manager
        -> each ONLINE cLunaNet
            -> each active transport device
```

Transport devices are not registered as independent scheduler entries. Each
network processes its devices successively. One device call advances bounded
RX and TX work; it may skip an inactive/down device.

The 1-kHz timer begins only after setup, so `up()` can arm a network without
starting it during configuration. The amount of work per tick must be locally
bounded even though stronger general WCET/overrun enforcement is future work.

> **TODO(LunaPLC):** Define and enforce a configured per-tick byte/frame budget and
general scheduler WCET monitoring. The initial low-bandwidth UART and fast MCU
provide sufficient margin; higher link rates or more devices invalidate that
assumption.

---

## 16. Diagnostics

Network and transport diagnostics follow
[System Diagnostics](../system-diagnostics.md).
`cLunaNet` owns or aggregates at least monotonic counters for:

- packets transmitted and received;
- ACK and NACK;
- timeout and retry;
- TX-pool exhaustion and high-water use;
- packet rejection and unknown-source discard;
- service `BUFFER_OVERFLOW`;
- per-transport error statistics attributed by ingress/egress device.

The layer detecting an event increments the authoritative counter. The network
may expose an aggregated or per-device view without moving responsibility for
the check. In particular, CRC remains packet-layer work even when its counter
is attributed to the ingress device.

Counters do not reset periodically. Reports derive rates/deltas from snapshots.

---

## 17. Error boundary

The general meaning of WARNING, ERROR and FATAL is defined only in
[Error Handling](../error-handling.md).

This subsystem reports:

- malformed transport frame: discard/resync and diagnostic counter;
- CRC-invalid packet: silent protocol discard, CRC counter, no ACK/NACK;
- valid oversized packet from a known peer: fatal configuration/firmware
  incompatibility;
- unknown source in static mode: silent discard;
- ordinary service capacity failure: NACK if possible plus WARNING;
- critical service capacity failure: FATAL;
- TX-pool exhaustion: deterministic local rejection and diagnostic event;
- UART/FIFO/software-RX overrun: FATAL realtime invariant violation.

No fatal path depends on successfully transmitting a diagnostic or NACK.

---

## 18. Explicitly deferred features

The canonical TODOs for discovery, addresses, broadcast, multi-hop and route
selection are maintained in [Network Topology](network-topology.md). Protocol
TODOs for duplicate suppression, fragmentation and security are maintained in
[Protocol Behaviour](protocols.md). Automatic health evaluation and system
reporting are maintained in [System Diagnostics](../system-diagnostics.md).

---

## 19. Architecture invariants

1. `cLuna` owns one central DeSAB stack/network manager.
2. One `cLunaNet` represents exactly one independent DeSAB domain.
3. `cLunaNet` owns all domain-local topology, packet resources and transport
   devices.
4. Private routing/dispatch helpers do not define parallel public paths.
5. The global namespace publishes only the central manager at `/net` and owns
   no network object.
6. Network topology and capacities are finalized before RUN.
7. Peer identity, numeric address and route are distinct concepts.
8. AddressTokens reference PeerRecord plus port and do not cache routes or
   communication state.
9. Service bindings belong to the network and are immutable after `up()`.
10. Services own accepted RX storage; the network owns the temporary RX packet.
11. ReplyTokens are transaction-local values, not persistent AddressTokens.
12. `cLunaNet` owns the only complete TX packet pool for its domain.
13. RAII reservation prevents abandoned TX slots.
14. The transport borrows an active TX slot and never owns a complete-packet
    queue.
15. ACK/NACK/retry are network responsibilities.
16. DeSAB runtime paths allocate no heap memory and grow no structures.
17. Devices are processed through the network manager's 1-kHz hierarchy, not
    as independent scheduler entries.
18. Diagnostics are monotonic, bounded state and never justify hidden queues.
