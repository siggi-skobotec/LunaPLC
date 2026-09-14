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
but must not be interpreted as an implementation claim. The V1 packet profile
is a strict whitelist defined in [Packet Structure](packet-structure.md).
Unsupported or reserved semantics are not ignored.

---

## 3. Receive acceptance

The receive sequence is:

```text
complete transport frame
    -> packet-layer CRC/format validation
    -> local destination and known-source check
    -> V1 profile and hop-count admission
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

A CRC-valid packet from a known peer that violates the V1 flag/profile
whitelist is discarded without ACK or NACK, counted and reported as a local
Luna ERROR. A hop-count limit violation is likewise discarded without a wire
response and reported through its dedicated diagnostics/error code. These are
local admission failures, not Wire-NACK negotiation.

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

A service may copy the ReplyToken for a later application-level response. That
response is a new application transaction: it reserves a normal application TX
slot, receives a new `package_id` and uses the normal ACK policy of that new
send. The received `package_id` is reused only for the immediate ACK/NACK of the
original transaction.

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

For a valid normal packet, the network sends ACK/NACK only when `request_ack`
was set. A missing/closed destination binding maps to `FIREWALL_REJECTED`; a
service-reported payload/project incompatibility maps to
`PAYLOAD_OR_CONFIG_INCOMPATIBLE`; ordinary service storage exhaustion maps to
`BUFFER_OVERFLOW`. The exact control-packet forms are defined in
[Packet Structure](packet-structure.md). An invalid V1 profile, hop-limit
violation, CRC failure or unknown peer never produces a Wire-NACK.

A CRC-invalid packet is silently discarded and never NACKed.

Every received NACK:

- increments the NACK counter;
- raises at least a Luna WARNING with a specific DeSAB error code by default;
- may be escalated by reason and network/project policy.

For a network explicitly configured to aggregate expected peer
unavailability, `NACK(BUFFER_OVERFLOW)` remains counter-visible but does not
emit one warning per retry. All other NACK reasons retain their normal report.

An unknown but structurally valid reason still rejects the transaction, is
diagnosed as unknown and is not automatically retried. Malformed ACK/NACK
packets and well-formed late/unexpected responses follow the distinct discard
rules in [Packet Structure](packet-structure.md) and never receive a response.

Wire encoding and reason numbers are defined canonically in
[Packet Structure](packet-structure.md).

---

## 6. Sending and delivery policy

After a service commits a central TX-pool reservation, `cLunaNet` owns the
packet and the complete asynchronous transaction. The service receives no
later completion callback.

Without ACK, delivery is best effort. Loss is permitted for replaceable cyclic
state such as temperatures or status values.

With ACK, the network must obtain acknowledged storage acceptance or record the
defined final delivery failure. Unless the network explicitly aggregates
expected peer unavailability, that failure also enters the SPS/network error
path. The network owns:

- package ID assignment;
- ACK/NACK correlation;
- timeout tracking;
- retry counting and resubmission;
- final packet-slot release;
- diagnostics and policy escalation.

For the first implementation:

```text
ACK_TIMEOUT_MS = 1000
MAX_RETRIES    = 3
```

These values are supplied through the authoritative configuration boundary in
[Stack and Network Architecture](stack-architecture.md). `MAX_RETRIES` counts
retransmissions after the initial transmission.

Retries retain the original `package_id` and are requeued at the next sensible
network opportunity. No exponential backoff is used.

Retryable outcomes are:

- timeout;
- `NACK(BUFFER_OVERFLOW)`.

The following are not automatically retried:

- `PROTOCOL_NOT_SUPPORTED`;
- `PAYLOAD_OR_CONFIG_INCOMPATIBLE`;
- `FIREWALL_REJECTED`;
- unknown/invalid NACK reason.

After the retry limit, `cLunaNet` always records a final application-delivery
failure and releases the slot. The default operational-error policy also
reports a network/SPS delivery ERROR through the Luna error path. A configured
network carrying replaceable cyclic state may instead aggregate expected peer
unavailability: final delivery failures, application-TX pool exhaustion and
`NACK(BUFFER_OVERFLOW)` remain counted but do not emit one Luna message per
packet. The target application must then publish an explicit bounded link-health
state. Malformed traffic, incompatible rejection reasons and transport
integrity failures are never hidden by this policy. The sending service
receives no asynchronous completion.

---

## 7. Service capacity failure

If a service returns an ordinary capacity failure for a valid packet:

- the packet is not handed over;
- `NACK(BUFFER_OVERFLOW)` is sent when requested and still possible;
- Luna raises a WARNING;
- the service may independently escalate according to its domain knowledge.

There is no service-criticality or overflow-escalation field in the network
binding table. Only the service knows whether losing its data violates a local
hard invariant. A critical service invokes the central FATAL path itself. Once
FATAL is latched, ordinary WARNING/NACK work is no longer a prerequisite.

No intermediate network queue is introduced to hide insufficient service
capacity.

If no reserved control TX slot is available for a required ACK/NACK, the
network increments `control_tx_exhausted`, emits a WARNING, retains neither the
RX working packet nor a hidden queue and sends no response. The original sender
may later time out and follow its normal retry/error path. Automatic rate-based
escalation of repeated exhaustion is deferred to device/network health policy.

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
11. V1 profile or hop-limit violations produce local diagnostics/errors and no
    ACK/NACK response.
12. Service-domain criticality remains service policy, not binding metadata.
