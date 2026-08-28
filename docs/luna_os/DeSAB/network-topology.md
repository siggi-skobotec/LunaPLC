# DeSAB Network Topology

Status: canonical topology guideline
Scope: domains, participant identity, direct routes, domain isolation and
explicitly deferred topology features.

Class ownership and packet resources are defined in
[Stack and Network Architecture](stack-architecture.md). Wire format is defined
in [Packet Structure](packet-structure.md).

---

## 1. Domains

DeSAB is divided into independent network domains. One `cLunaNet` instance
represents exactly one domain and owns its domain-local runtime state.

A domain is identified locally by:

- its concrete `cLunaNet` instance;
- its copied symbolic name, for example `hauptnetz`.

There is no numeric network ID. `tLunaNetID` identifies a participant inside a
domain, not the domain itself. The same numerical participant ID may therefore
exist independently in two domains.

---

## 2. Strict domain isolation

A route never crosses from one `cLunaNet` into another implicitly.

```text
Domain A                         Domain B
participant 0x17                participant 0x17
      |                               |
      +-- unrelated identities ------+
```

If a controller participates in several domains, each participation has its
own network instance, peer registry, routes, services and packet resources.

Cross-domain application behaviour must terminate one transaction at a local
service and intentionally create another transaction in the other domain. A
`cLunaNet` or transport must never create a transparent bridge merely because both
domains exist on the same MCU.

---

## 3. Current direct static topology

The first productive topology consists of statically configured, direct links.

```text
Server <----------------> Client
       configured link
```

Every participant has:

- a firmware/project-defined local NetID;
- statically registered expected peers;
- explicitly configured transport devices;
- explicit direct routes for required destinations.

The route representation is sufficient as:

```text
destination NetID -> local transport device
```

`cLunaNet` must not infer a default route from the existence of only
one device. A later third participant likewise requires its own explicit route.

---

## 4. Peer identity, address and route

These concepts are distinct:

```text
PeerRecord
    = who is the participant?

tLunaNetID
    = its numerical address inside this domain

Route
    = through which configured transport is it reached?
```

The symbolic peer identity and physical device attachment are expected to be
stable for normal SPS runtime. A future commissioning/replacement mechanism may
change a peer's numeric address, but it must update peer and route state
atomically and is not part of the current implementation.

An AddressToken references PeerRecord plus port. It does not cache a route, so
a future controlled address update need not invalidate every token.

---

## 5. Physical attachment

A DeSAB transport device represents one concrete local attachment such as
physical UART7. Its hardware identity is not cosmetically renumbered.

Normal runtime does not move a peer between arbitrary devices. A different
physical attachment is a topology/configuration change and therefore requires
setup/recommissioning semantics, not ordinary route aging.

Transport-native endpoint information remains inside the transport. The raw
DeSAB packet carries only final logical source/destination endpoints for its
current domain.

---

## 6. Receive admission

The current network accepts only direct unicast for its local NetID.

An incoming packet is processed only when:

- packet integrity is valid;
- its destination is the local NetID;
- its source NetID has a registered PeerRecord;
- its destination port has a valid service binding or yields a defined NACK.

Packets for another destination are discarded; they are not forwarded.
Unknown sources are silently discarded and do not create peers, tokens or
routes at runtime.

Broadcast markers remain reserved in the packet format but broadcast is not
processed in the first version.

---

## 7. Local autonomy

DeSAB is coordination communication, not a hard-real-time dependency.
Time-critical control remains on the Luna node that owns the relevant hardware.

Loss of a peer or network may set network/peer health state and raise Luna
errors, but the runtime does not invent machine-specific safety policy. The
application/project defines which local operation may continue and which
coordinated functions must stop.

---

## 8. Project-wide identity data

Concrete participant IDs and future global SPS node/label identifiers belong
to one project-wide data source shared by all MCUs of the same SPS project.

```cpp
class cLunaProjectData
{
public:
    static constexpr tLunaNetID E31B_ID{...};
    static constexpr tLunaNetID IMX8M_M4_ID{...};
};
```

The project-data file is not a manager and contains no runtime network state.
A temporary shared include directory is acceptable until generated SPS project
data replaces the handwritten representation.

---

## 9. Future topology work

The following architecture is deliberately not implemented by the static first
profile.

> **TODO(LunaPLC):** Define master admission and commissioning before a configured
master may assign identities or authorize placement. Current firmware uses
shared static project data and has no dynamic master protocol.

> **TODO(LunaPLC):** Define bounded WHO_HAS/I_HAVE discovery and route repair before
routes may be learned or changed during RUN. Current routes are complete,
direct and setup-locked.

> **TODO(LunaPLC):** Define dynamic address assignment and atomic peer/route update
before a participant address may change at runtime. Current NetIDs remain fixed
for the whole RUN phase.

> **TODO(LunaPLC):** Define forwarding, hop-limit handling, route metrics, aging and
loop prevention before multi-hop or redundant topology is admitted. Current
networks never forward packets for another destination.

> **TODO(LunaPLC):** Define broadcast admission, bounded fan-out and duplicate
suppression before broadcast is processed. Current networks accept unicast
only.

Runtime authentication, replay protection and security negotiation are
protocol concerns and their canonical TODO is maintained in
[Protocol Behaviour](protocols.md).

---

## 10. Topology invariants

1. One `cLunaNet` represents one independent domain.
2. A domain has a symbolic name but no numeric network ID.
3. `tLunaNetID` identifies a participant only within one domain.
4. Domains never route into one another implicitly.
5. Current routes are explicit direct destination-to-device mappings.
6. A sole transport device is never inferred as an implicit route.
7. Peer identity, numeric address and physical route remain separate.
8. Expected peer/device attachment is stable during normal RUN.
9. Unknown sources create no runtime state.
10. Broadcast, discovery, forwarding and dynamic addresses are not implemented.
11. Transport-native addressing remains outside the DeSAB packet.
12. Local hard-real-time control never depends on DeSAB delivery.
