# DeSAB Design Documentation

This directory contains the canonical LunaOS design contracts for DeSAB. Each
rule is defined in the document that owns its technical scope; this index only
provides navigation and does not redefine those rules.

## Reading order

1. [Stack and network architecture](stack-architecture.md) — `cLunaNet`, setup,
   ownership, services, packet resources and cyclic execution.
2. [Packet structure](packet-structure.md) — canonical packet representation,
   header, payload, CRC and wire-level packet fields.
3. [Protocol behaviour](protocols.md) — receive acceptance, ACK/NACK semantics,
   delivery policy and deliberately deferred protocols.
4. [Network topology](network-topology.md) — domains, peer identity, static
   routes and future topology work.
5. [UART transport](uart-transport.md) — boundary to `cUART`, framing, masking,
   parser state and transport errors.

## Related LunaOS contracts

- [Namespace architecture](../namespace/namespace-architecture.md)
- [Device Registry](../devices/device-registry.md)
- [Device booking](../devices/device-booking.md)
- [Application and hardware ownership](../application-hardware-architecture.md)
- [Error handling](../error-handling.md)
- [System diagnostics](../system-diagnostics.md)

Before changing packet, routing, discovery, commissioning, security or
transport behaviour, read every DeSAB document whose scope is affected. Wire
format and protocol changes are compatibility-sensitive.

