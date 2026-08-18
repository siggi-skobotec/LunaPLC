# DeSAB Network Topology and Routing Architecture

Status: design reference  
Scope: logical topology, destination-based routing, transport separation, discovery, commissioning, placement protection, master topology and degraded operation.

For packet structure, protocol/version handling, CRC, payload rules and the security roadmap, see:

`packet-and-protocols.md`

For the high-level Luna architecture and agent guidance, see:

`../../AGENTS.md`

---

## 1. Core topology model

DeSAB connects intelligent Luna nodes.

The network is deliberately split into two responsibilities:

```text
DeSAB routing
    |
    | chooses a local route toward the final DeSAB destination
    v
Transport
    |
    | performs any transport-native addressing or delivery
    v
physical/native communication system
```

The raw DeSAB packet always carries the **final logical DeSAB destination**.

Intermediate DeSAB nodes are not encoded into the packet as a source route.

Each router independently decides how to forward the packet from its own local point of view.

---

## 2. Destination-based forwarding

A normal DeSAB router does not need to know the complete path to a destination.

Its routing knowledge is conceptually:

```text
destination -> best local route / transport
```

Example:

```text
Destination D -> UART4
Destination E -> Ethernet0
Destination F -> CAN1
```

If A sends a packet to D through B and C:

```text
A -> B -> C -> D
```

the packet remains logically:

```text
source      = A
destination = D
```

A only needs to know which of its own routes should be used for D.

B receives the packet, reads destination D, and independently selects its own route.

C does the same.

No router must know the full sequence `A -> B -> C -> D`.

---

## 3. No generic DeSAB next-hop identity

The generic DeSAB routing model does **not** require a logical DeSAB next-hop address to be stored in the routing table or inserted into the packet.

For simple point-to-point links this would add information that is not needed.

For addressed networks, native endpoint selection belongs to the transport layer.

The generic router therefore operates on:

```text
final DeSAB destination
        +
selected local route / transport
```

Transport implementations may internally maintain their own next-hop or endpoint information if their native communication model requires it.

That transport-local information is not part of generic DeSAB routing.

---

## 4. Transport-local endpoint resolution

Some transports need no additional addressing.

Example:

```text
DeSAB destination D -> UART4
```

If UART4 has exactly one peer, the selected interface already determines how the packet is physically delivered.

Other transports may need additional state.

Example:

```text
DeSAB router:
    D -> Ethernet0

Ethernet0:
    D -> native endpoint information
```

The Ethernet transport may internally resolve D through:

- a cached IP address
- a hostname/domain
- a transport-local service name
- a connection/session
- another native endpoint representation

The exact mechanism is transport-specific.

The same principle applies to other addressed transports.

Examples:

```text
D -> fieldbus station
D -> Modbus unit
D -> CAN destination
D -> another native bus endpoint
```

The transport owns this information because only the transport understands its native address space.

If a transport is not present, its endpoint table or resolver does not need to exist.

---

## 5. Name resolution inside a transport

A transport may use a name-based resolution mechanism instead of permanently binding DeSAB destinations to native numeric addresses.

For Ethernet, a DNS-like service may map a stable logical service/device name to a current network endpoint.

Conceptually:

```text
DeSAB destination
        |
        v
transport-local logical name
        |
        v
name resolution
        |
        v
cached IP/native endpoint
```

This is optional transport behavior.

Static or previously resolved addresses may be cached according to their validity rules.

Transport-level name resolution must not become part of the hard real-time application path.

---

## 6. Field network and controller backbone

Luna distinguishes between **local field topology** and **controller/backbone topology**.

### 6.1 Local field topology

Sensors and actuators should normally be connected through direct or tightly controlled local interfaces.

Typical examples:

- point-to-point UART
- RS-485
- CAN
- GPIO
- analog interfaces
- similarly direct embedded buses

These connections are physically meaningful and may be used for commissioning and placement validation.

### 6.2 Controller backbone

Ethernet is primarily used as a bridge between intelligent Luna PLC nodes.

Typical architecture:

```text
local devices
     |
   PLC A
     |
  Ethernet
     |
   PLC B
     |
local devices
```

Ethernet is not intended to make arbitrary high-bandwidth devices part of DeSAB.

High-performance systems may use Luna as a subordinate sensor/actuator PLC subsystem.

---

## 7. Third-party devices

DeSAB is the native communication protocol **between Luna nodes**.

A third-party device using Modbus, CANopen, a vendor protocol or another native interface is not automatically a DeSAB node.

The Luna controller that owns the physical interface performs the translation.

Example:

```text
remote Luna application
        |
      DeSAB
        |
local Luna controller
        |
abstract device API
        |
native protocol
        |
third-party device
```

The remote application communicates with the Luna controller, not directly with the native third-party bus.

This keeps bus types, register layouts and electrical details local to the hardware-owning node.

---

## 8. Local autonomy

DeSAB is explicitly not a hard real-time communication system.

Time-critical behavior must remain local to the node that owns the relevant hardware.

Example:

```text
Master:
    "fill to 50.4 kg"

Local weighing PLC:
    open gate
    measure locally
    detect threshold locally
    close gate locally
    report completion through DeSAB
```

The filling decision must not depend on a DeSAB round trip.

Nodes may publish state periodically and send prompt event/trigger messages when significant thresholds or states change.

Such triggers are low-latency notifications, not hard real-time guarantees.

---

## 9. Route discovery

Local route tables may be incomplete.

A router may discover routes dynamically using system mechanisms such as:

```text
WHO_HAS(destination)
```

If a node does not know how to reach D, or its stored route has become invalid, it may perform discovery.

A successful discovery updates local forwarding knowledge:

```text
D -> selected local route / transport
```

On an addressed transport, the same discovery process may also allow that transport to learn or refresh its own native endpoint state.

These are separate results:

```text
DeSAB router learns:
    D -> Ethernet0

Ethernet0 learns:
    D -> native endpoint X
```

---

## 10. The master topology

The configured master maintains the authoritative technical topology of the complete Luna plant.

This is different from the local operational routing tables held by ordinary nodes.

Conceptually:

```text
Local route table
    = how this node currently forwards packets

Master topology
    = authoritative technical structure of the configured plant
```

The master knows the complete technical tree and valid paths for known plant devices.

This topology is also used for:

- commissioning
- role binding
- placement validation
- routing assistance
- device replacement
- plant-name resolution
- security and audit

---

## 11. Route to the master

Every admitted Luna node must maintain a valid route to the configured master.

This route is a network invariant for normal operation.

A node may have incomplete knowledge of other destinations, but it must still know how to contact the master.

Therefore failure of local discovery does not automatically make a known plant device permanently unreachable.

---

## 12. Routing assistance

If a node cannot determine a usable route to a known destination, it may request help from the master.

Conceptually:

```text
local route exists
    -> forward normally

route unknown/invalid
    -> WHO_HAS / local discovery

still unresolved
    -> request routing assistance from master
```

The exact protocol is defined separately.

The master may provide route information or otherwise assist delivery using its authoritative topology.

This makes dynamic discovery an optimization and recovery mechanism rather than the sole source of network truth.

---

## 13. Automatic commissioning

The application describes not only control logic but also the expected functional and technical plant structure.

Luna uses that information during first commissioning to minimize manual device assignment.

Example:

```text
Application expects:
    one 100 kg feed scale

Discovery finds:
    one compatible 100 kg scale
```

The assignment is unambiguous and should be automatic.

If several identical devices exist, topology provides additional context.

Example:

```text
SubPLC5
 ├─ FeedScale
 └─ FeedGate
```

A compatible scale physically discovered on SubPLC5 is the natural candidate for `FeedScale`.

The operator should only be asked when the assignment cannot be derived safely.

---

## 14. Expected and discovered topology

Commissioning compares two models:

```text
EXPECTED TOPOLOGY
from the application
        |
        | matching
        v
DISCOVERED TOPOLOGY
from real hardware
```

Matching may use:

- expected device type
- capabilities
- owning PLC/controller
- local bus/interface
- functional relationship to nearby devices
- previously established configuration

During initial commissioning, a compatible unknown device found at an expected unused position may be accepted automatically.

Example:

```text
Application:
    SPS3 / Bus7 -> TemperatureSensor

Discovered:
    SPS3 / Bus7 -> compatible unknown UUID
```

If there is no ambiguity, Luna may bind this device to the expected role without asking the operator.

---

## 15. Device identities

Luna separates:

```text
hardware identity
    UUID of concrete hardware

plant identity
    human-readable role/name

network identity
    current DeSAB address

transport identity
    IP/native bus endpoint
```

The UUID is a hard identity used primarily for security, admission and audit.

The plant role describes the function in the machine and is intentionally transferable to replacement hardware.

Example:

```text
Feed_Scale_1
```

may remain the same even when the physical sensor is replaced and receives a new UUID and DeSAB address.

---

## 16. Placement protection

After commissioning, physical attachment may become part of the security/configuration model for local field devices.

Example:

```text
Sensor_17
expected: SPS3 / Bus3
found:    SPS3 / Bus7
```

A known device appearing on a different local route is not automatically accepted as valid.

Possible causes include:

- two sensors were physically exchanged
- wiring was changed intentionally
- a technician connected the device incorrectly

The local controller reports the mismatch to the master.

The operator may then explicitly confirm the new physical arrangement or correct the wiring.

Important distinction:

```text
Discovery:
    where is the device reachable?

Security/configuration:
    is that placement allowed?
```

---

## 17. Placement protection boundary

Placement protection is meaningful where route identity corresponds to a controlled physical connection.

Examples:

```text
UART3
RS-485 branch
local CAN branch
physical I/O connector
```

It is normally not inferred from a shared Ethernet backbone.

On Ethernet, physical placement is primarily a concern of the higher-level network architecture unless the infrastructure provides a reliable attachment identity.

Therefore a legitimate change in backbone routing must not automatically be treated as a sensor misplacement.

---

## 18. Master role

Master is a configured runtime role, not a dedicated hardware class.

Any suitably equipped Luna controller may be configured as master.

Examples may include:

- a controller designed primarily as a master
- a normal N946-based I/O controller with sufficient storage and operator connectivity
- another capable Luna controller

The master role is loaded from the application configuration.

It does not migrate dynamically during normal operation.

A master must have sufficient resources for the configured plant, including where required:

- storage for the machine-readable application
- program distribution/delegation
- persistent logging
- operator interface
- authoritative topology
- naming and admission services
- routing assistance

---

## 19. Master loss and DEGRADED operation

Loss of communication with the configured master does not automatically require local shutdown.

A node enters:

```text
DEGRADED
```

The application defines which functions remain safe and available.

Examples:

- maintain a local temperature loop
- continue local safety functions
- allow local HMI operation
- allow a local operator to start a self-contained process

Functions requiring global coordination may be blocked.

The runtime must not invent application safety policy.

When the master becomes reachable again, state may need to be resynchronized before normal coordinated operation resumes.

---

## 20. Multi-hop and redundant routes

DeSAB may use multi-hop and redundant topology.

Example:

```text
        B
       / \
      A   D
       \ /
        C
```

A may have more than one usable local route toward D.

The router may choose the best currently valid route according to its routing metric/policy.

The router still does not need to know the complete remote topology.

The exact metric algorithm, route aging and tie-breaking policy are separate implementation decisions.

---

## 21. Loops

Destination-based distributed routing can form temporary loops when routing knowledge is stale or inconsistent.

The packet hop/metric field exists partly to bound such behavior.

No packet may circulate indefinitely.

Discovery protocols such as `WHO_HAS` must likewise be designed to avoid uncontrolled propagation and repeated loops.

The exact loop-prevention algorithm is defined separately from this topology model.

---

## 22. Broadcast

Broadcast traffic may require forwarding through multiple local routes.

The router controls DeSAB-level broadcast forwarding.

Each transport only handles delivery through its own native medium.

Broadcast behavior must remain bounded and account for:

- duplicate suppression
- loop prevention
- lifetime
- queue priority
- transport limitations

A broadcast must not depend on knowledge of the complete global path at each router.

---

## 23. Architecture invariants

Unless explicitly revised, the following are canonical:

1. DeSAB packets carry the final logical destination.
2. Intermediate DeSAB nodes are not encoded as a source route.
3. A normal router stores `destination -> best local route/transport`.
4. Generic DeSAB routing does not require a logical next-hop address.
5. Transport-native endpoint state belongs to the transport.
6. Point-to-point UART behavior must not define generic routing assumptions.
7. Local routing tables may be incomplete.
8. The configured master maintains the authoritative complete technical topology.
9. Every admitted node maintains a valid route to the master.
10. Local discovery optimizes or repairs routing; it is not the sole source of topology truth.
11. Field-device placement may be security-relevant on direct/local links.
12. Shared backbone routing changes are not automatically placement violations.
13. DeSAB is not part of hard real-time control loops.
14. Application-facing behavior remains independent from native transport details.

---

## 24. Intentionally open decisions

The following are not fixed by this document:

- exact route-table structure
- route metric calculation
- route aging/timeouts
- `WHO_HAS` packet encoding
- duplicate discovery suppression
- exact routing-assistance protocol
- whether the master returns route data or relays a packet in specific cases
- transport endpoint table structure
- Ethernet name-resolution mechanism
- cache validity rules
- broadcast duplicate detection
- exact resynchronization protocol after `DEGRADED`
- persistent representation of the master topology

Do not infer these details from the current UART implementation.

Make any newly required architectural choice explicit before treating it as canonical.
