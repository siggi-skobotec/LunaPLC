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

### Multicore scope revision, 2026-09-17

The [first multicore work package](../development/shared-memory-work-order.md)
keeps every DeSAB network, service and device on the logical main core. No
remote-device packet bridge is implemented now. The earlier proposed shared RX/TX
slots and independent physical transport worker are deferred; current central
TX-pool ownership and processing rules below remain unchanged. A future bridge,
if needed, is to be considered at router level in a separate design. LAN
transport/framing/ports are not prerequisites for multicore qualification.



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
└── central DeSAB network container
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

The central DeSAB network container:

- is owned by `cLuna`;
- creates and owns `cLunaNet` instances;
- owns copied domain names and the default-domain alias;
- exposes setup-time domain registration and name resolution;
- dispatches the 1-kHz network processing call to its armed/online networks;
- does not select domain-local routes.

`cLunaNet` owns all state that exists only inside one domain. It may use narrow
private helper types for route lookup, service dispatch or transactions, but
there is no public `cDeSABRouter` or domain-local `cDeSABManager` layer. Private
helpers do not own parallel topology or packet paths. There is one canonical
send path and one canonical service-binding table per network.

The C++ ownership order must make every non-owning reference disappear before
its target. The required effective construction/lifetime order is Device
Registry, central network container, then Namespace publication; destruction is
the reverse. Scheduler/callback activity must stop before callback targets are
destroyed in host tests. During normal embedded operation these system-lifetime
objects are not regularly destroyed.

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
to the central DeSAB network container. The remaining subpath is delegated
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

For the current LunaPLC version, `mcu_parameter.h` is the single authoritative
MCU/project configuration source. It provides the local maximum DeSAB payload,
global hop-count limit and required network, table, UART, transport and pool
capacities. Service-private RX capacity remains a property of the service. No
second DeSAB configuration source may override or duplicate these values.
Each firmware build must resolve exactly one such header. Different target
builds may have target-specific `mcu_parameter.h` files, but a build must never
combine them or obtain the same DeSAB value from another header. Shared
wire values must be kept identical for all participating firmware.

### Current rule: initial static sizing

The participating first-build targets use these local capacities:

```text
networks                 1
peers/routes             4 / 4 per network
service bindings         8 per network
AddressTokens            8 per network
transport devices        1 per network
central TX slots         8 per network
reserved control slots   2 of the 8 TX slots
UART RX/TX rings         128 / 128 bytes
decoded transport frame  80 bytes
ACK timeout              1000 ms
maximum retries          3
hop-count limit          8
```

Control traffic first uses the reserved tail of the central pool and may also
use an otherwise free application slot. Application reservations can never use
the two reserved slots. Control slots are submitted before queued application
slots on the same processing pass.

**Reason:** these values bound the known two-participant, one-link bring-up
topology with explicit headroom while keeping every runtime structure small and
predictable. The 80-byte decoded frame buffer exceeds the 63-byte maximum raw
V1 packet without becoming a second packet queue.

**Future direction:** generated SPS project data shall calculate target-local
capacities from declared peers, services and links. Capacity changes remain
explicit configuration changes and must be verified against measured scheduler
load before deployment.

For the current LunaPLC version:

```text
MAX_DESAB_PAYLOAD = 40 bytes
```

Concrete remaining capacities and TX-pool formula tuning are configuration
values, not wire-protocol invariants.

This arrangement is deliberately pragmatic. It gives the first multi-MCU
implementation one simple compile-time authority while SPS project generation
does not yet exist.

> **TODO(LunaPLC):** Move suitable MCU/project DeSAB values from
`mcu_parameter.h` into one generated SPS/project configuration layer when the
project generator is implemented. The current header remains binding until the
replacement becomes canonical; adding an intermediate parallel source is not
permitted.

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

Current project participant IDs are declared once in
`src/config/luna_project_ids.hpp`. Each target's authoritative
`mcu_parameter.h` includes that shared identity file and selects its local and
peer IDs. Consequently production code still consumes configuration only
through exactly one `mcu_parameter.h`; the shared file is project identity data,
not a competing capacity or protocol-configuration source. IDs are copied into
network-owned runtime state during setup, not mutable network-manager state.

**Reason:** all firmware images of one static SPS project must compile the same
participant identities without duplicating numeric literals in target headers.

**Future direction:** the SPS project generator shall generate the identity
file and target selections together.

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

Ingress-device identity is local diagnostic metadata only. A known peer is not
rejected because a packet arrived through a device other than its configured TX
route; the mismatch is counted/reported. Replies always use the peer's
canonical static TX route, never an inferred reverse ingress route.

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
configuration are complete; creation fails if the peer or required static
configuration is missing. Discovery-related states such as `PENDING` are not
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
supported. A registered service must have system lifetime and outlive every
binding that references it. Services and other callback targets are directly or
indirectly owned by `cApp`, `cLuna` or another system-lifetime object. The
embedded RUN/FATAL model does not normally destroy these objects; host tests
must stop scheduler/callback activity before destroying their fixtures.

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

If a service copies the token for a later application response, it uses only
the peer/port addressing information. The later response reserves a normal
application TX slot, receives a new `package_id` and follows the normal ACK
policy. The received ID is reused only by the immediate ACK/NACK transaction.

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

If a service returns an ordinary capacity failure for a valid packet:

- it does not receive ownership;
- `NACK(BUFFER_OVERFLOW)` is generated when possible and requested;
- Luna emits a WARNING;
- the service may independently escalate according to its domain knowledge.

The binding table contains no service-criticality/overflow policy. A service
whose own hard invariant is violated invokes the central FATAL path itself.
After FATAL is latched, sending a WARNING or NACK is not a prerequisite.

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

If a required ACK/NACK cannot reserve a control slot, `cLunaNet` increments
`control_tx_exhausted`, emits a WARNING, creates no side queue and immediately
releases the RX working packet. The original sender may later time out and use
its normal retry/error path. One exhausted control slot is not FATAL.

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

`cLunaNet` must achieve acknowledged service acceptance or record the defined
final delivery failure. The default policy also raises the network/SPS error.
A network carrying replaceable cyclic status may explicitly aggregate expected
peer unavailability and expose it through counters plus a target-local health
state instead. Retry, NACK and timeout remain internal network responsibilities
and are not delegated back to the simple sender.

ACK means only that the destination service accepted the packet into its own
receive storage. It does not confirm semantic payload processing.

Every received NACK increments diagnostics and generates at least a Luna
WARNING by default. Aggregate peer-unavailability policy may keep only
`BUFFER_OVERFLOW` counter-visible; incompatible and malformed traffic keeps its
normal report. Further escalation depends on its reason and central
network/project policy. NACK and timeout remain diagnostically distinct.

The current configuration uses an ACK timeout of 1000 ms and at most three
retries. Retries retain the transaction's `package_id`; no exponential backoff
or free-ID management is introduced. Timeout and `BUFFER_OVERFLOW` are
retryable. Protocol/config incompatibility, firewall rejection and unknown
NACK reasons are not automatically retried. Packet wire details and the reason
table are canonical in [Packet Structure](packet-structure.md).

---

## 15. Cyclic processing

The scheduler-visible hierarchy is:

```text
Luna 1-kHz FastTrack
    -> central DeSAB network container
        -> each ONLINE cLunaNet
            -> each active transport device
```

Transport devices are not registered as independent scheduler entries. Each
network processes its devices successively. One device call advances bounded
RX and TX work; it may skip an inactive/down device.

The 1-kHz timer begins only after setup, so `up()` can arm a network without
starting it during configuration. The network processes the bounded work held
by its configured transport buffers deterministically. Version 1 does not
introduce an artificially small per-tick byte quota that could remain below the
maximum sustained input rate.

> **TODO(LunaPLC):** Add general scheduler/WCET monitoring and explicit
per-subsystem execution budgets when faster links, more devices or measured
runtime load make the current bounded-buffer/1-kHz assumption insufficient.
The current static topology, configured buffers and approximately 100-kbaud
UART links provide the initial operating assumption.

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
- profile and hop-limit rejection;
- exhausted control TX reserve;
- ingress/route mismatch;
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
- oversized incoming transport frame: discard/resync, counter and WARNING;
- incompatible V1 profile from a known peer: discard, counter, no response and
  local Luna ERROR;
- hop-count limit reached: discard, counter, no response and configured Luna
  error;
- unknown source in static mode: no wire response or runtime identity;
  increment the local discard diagnostic without requiring a WARNING;
- ordinary service capacity result: NACK if requested/possible plus WARNING;
- service-internal critical capacity failure: the service invokes FATAL;
- exhausted control TX reserve: no response, counter and WARNING;
- TX-pool exhaustion: deterministic local rejection and diagnostic event;
- UART/FIFO/software/transport RX byte loss: FATAL realtime invariant
  violation.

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

1. `cLuna` owns one central DeSAB network container.
2. One `cLunaNet` represents exactly one independent DeSAB domain.
3. `cLunaNet` owns all domain-local topology, packet resources and transport
   devices.
4. Private routing/dispatch helpers do not define parallel public paths.
5. The global namespace publishes only the central container at `/net` and owns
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
17. Devices are processed through the network container's 1-kHz hierarchy, not
    as independent scheduler entries.
18. Diagnostics are monotonic, bounded state and never justify hidden queues.
