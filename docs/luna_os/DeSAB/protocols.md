# DeSAB Protocol Behaviour

Status: canonical protocol-semantics guideline
Scope: protocol dispatch, ACK/NACK/retry behaviour, first-version service
semantics and deliberately deferred protocols.

Wire fields, flags, CRC and NACK encoding belong to
[Packet Structure](packet-structure.md). Topology belongs to
[Network Topology](network-topology.md); resource ownership and execution
belong to [Stack and Network Architecture](stack-architecture.md).

---

## 1. Protocol layering

The DeSAB base layer provides:

- logical source and destination endpoints;
- bounded payload transport;
- packet integrity through CRC32C;
- optional ACK/NACK transactions;
- protocol identification;
- bounded retry and timeout handling.

The `cLunaNet` network layer does not interpret application payload semantics. A
Service selected by destination port handles its own payload protocol after it
has accepted the packet into service-owned storage.

Transport framing, masking and UART recovery are not DeSAB packet protocols.

---

## 2. Current static protocol profile

The first productive profile supports:

- statically configured local and peer NetIDs;
- direct unicast between known peers;
- explicit static routes;
- fixed service bindings;
- optional ACK/NACK;
- bounded timeout and retry;
- idempotent state-oriented application messages.

It does not currently support:

- participant admission or commissioning;
- master protocols;
- dynamic address assignment;
- WHO_HAS/I_HAVE discovery;
- dynamic or alternative routing;
- multi-hop forwarding;
- broadcast processing;
- runtime security negotiation;
- fragmentation;
- duplicate suppression.

Reserved packet fields and flags for future features remain in the wire header
but must not be interpreted as an implementation claim.

---

## 3. Receive acceptance

The receive sequence is:

```text
complete transport frame
    -> packet-layer CRC/format validation
    -> local destination and known-source check
    -> destination-port lookup
    -> service-owned RX storage reservation
    -> packet copy
    -> synchronous receive trigger
```

A packet is accepted only after the complete packet has been copied into
service-owned receive storage. Payload processing may happen later.

Failures before trustworthy packet reconstruction do not produce a response.
Unknown sources in the static profile are silently discarded and create no
runtime identity.

---

## 4. ACK semantics

ACK means only:

> The destination service accepted the packet into its own receive storage.

ACK does not mean:

- the service has semantically validated the payload;
- a control action has already executed;
- the physical process reached a requested state;
- an application transaction committed.

When ACK was requested, `cLunaNet` generates the response synchronously after
successful service-storage handoff, using a compact ReplyToken. The original RX
working packet is not retained.

---

## 5. NACK and timeout

NACK is an explicit remote rejection. Timeout means that no matching ACK/NACK
arrived before the configured deadline. They may enter the same bounded retry
engine but remain separate diagnostic results.

Typical trustworthy rejection reasons include:

- destination port closed or unregistered (`FIREWALL_REJECTED`);
- normal service has no free RX storage (`BUFFER_OVERFLOW`);
- protocol unsupported;
- another explicitly defined receiver rejection.

A CRC-invalid packet is silently discarded and never NACKed.

Every received NACK:

- increments the NACK counter;
- raises at least a Luna WARNING with a specific DeSAB error code;
- may be escalated by reason and network/project policy.

Exact wire numbers remain defined by
[Packet Structure](packet-structure.md) once finalized.

---

## 6. Sending and delivery policy

After a service commits a central TX-pool reservation, `cLunaNet` owns the
packet and the complete asynchronous transaction. The service receives no
later completion callback.

Without ACK, delivery is best effort. Loss is permitted for replaceable cyclic
state such as temperatures or status values.

With ACK, the network must obtain acknowledged storage acceptance or raise the
defined SPS/network error. The network owns:

- package ID assignment;
- ACK/NACK correlation;
- timeout tracking;
- retry counting and resubmission;
- final packet-slot release;
- diagnostics and policy escalation.

Concrete retry counts, timeout durations and reason-specific retry policy are
bounded configuration values that remain intentionally open.

---

## 7. Service capacity failure

If a normal service cannot accept a valid packet:

- the packet is not handed over;
- `NACK(BUFFER_OVERFLOW)` is sent when requested and still possible;
- Luna raises a WARNING;
- the service's project policy may escalate to ERROR or FATAL.

If a critical system/emergency service cannot accept a packet, the condition is
FATAL. The fatal path does not wait for NACK transmission.

No intermediate network queue is introduced to hide insufficient service
capacity.

---

## 8. Duplicate semantics

Retries can cause duplicate delivery. Until bounded duplicate suppression is
implemented, DeSAB application messages must express idempotent state:

```text
desired value = X
enable = TRUE
target speed = Y
```

Non-idempotent toggle, increment, event or exactly-once semantics are forbidden
on this profile.

> **TODO(LunaPLC):** Add bounded duplicate suppression before protocols may expose
non-idempotent operations. Idempotent state assignment is sufficient for the
current SPS data model; event/exactly-once semantics invalidate it.

---

## 9. Deliberately deferred protocols

Topology TODOs for admission, commissioning, addresses, discovery, broadcast
and multi-hop routing are defined canonically in
[Network Topology](network-topology.md).

> **TODO(LunaPLC):** Define runtime authentication, replay protection and security
negotiation before untrusted/dynamically admitted peers are supported. The
current profile uses static trusted project configuration and CRC is not
security.

> **TODO(LunaPLC):** Define fragmentation and reassembly before messages may exceed
the configured single-packet payload. Current messages fit into one bounded
packet.

---

## 10. Protocol invariants

1. Protocol dispatch occurs only after successful packet integrity validation.
2. The network does not interpret application payload semantics.
3. ACK confirms storage acceptance only.
4. NACK and timeout remain distinct.
5. CRC-invalid and unknown-source packets produce no response.
6. ACK/NACK/retry state is owned by `cLunaNet`.
7. Services receive no asynchronous TX completion after commit.
8. Retry state and capacity are bounded before RUN.
9. No hidden queue compensates for service or transport overload.
10. First-profile application operations are idempotent state assignments.
