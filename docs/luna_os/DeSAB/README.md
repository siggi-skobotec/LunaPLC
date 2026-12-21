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

## Canonical responsibility map

- `stack-architecture.md`: `cLunaNet`, central multi-network container,
  ownership/lifetime, peers, routes, bindings, packet pools, ReplyToken,
  lifecycle, authoritative configuration boundary and 1-kHz execution.
- `packet-structure.md`: header, flags, hop count, CRC, serialization,
  `package_id`, ACK/NACK wire forms and NACK reason values.
- `protocols.md`: receive/delivery meaning, service acceptance, retry policy and
  deliberately deferred application/protocol features.
- `network-topology.md`: domains, peer identity, direct routes, ingress meaning
  and deferred topology features.
- `uart-transport.md`: `cUART`/`cDeSAB_UART_Device` boundary, UART framing,
  escaping, parser/encoder state, transport buffers and UART error handling.
- `../system-diagnostics.md`: authoritative event/counter ownership, future
  health evaluation and future streaming system report.
- `../error-handling.md`: system-wide WARNING, ERROR, FATAL and fail-safe
  semantics.

## Related LunaOS contracts

- [Multicore](../multicore.md) — binding main-core DeSAB ownership and device
  management; a later router-level bridge remains deferred.
- [User-Memory](../user-memory.md) — binding PLC-object placement and access.

- [Namespace architecture](../namespace/namespace-architecture.md)
- [Device Registry](../devices/device-registry.md)
- [Device booking](../devices/device-booking.md)
- [Application and hardware ownership](../application-hardware-architecture.md)
- [Error handling](../error-handling.md)
- [System diagnostics](../system-diagnostics.md)

Before changing packet, routing, discovery, commissioning, security or
transport behaviour, read every DeSAB document whose scope is affected. Wire
format and protocol changes are compatibility-sensitive.
