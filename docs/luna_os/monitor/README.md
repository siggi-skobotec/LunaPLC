# Luna Monitor architecture

Status: canonical design for the local Luna diagnostic and operating interface

This documentation defines the compact point-to-point interface between a
LunaOS target, the Python monitor bridge and a transport-independent browser
frontend. It is deliberately separate from DeSAB.

## Documents

Read these documents in order:

1. [Service architecture](service-architecture.md) — LunaOS ownership,
   registration, lifecycle, realtime boundary and Process-ID mapping.
2. [UART wire protocol](uart-wire-protocol.md) — byte-exact framing, message
   types, error handling and recovery from a damaged stream.
3. [Python bridge](python-bridge.md) — UART ownership, client activity, in-memory state
   and HTTP/JSON API.
4. [Web interface](web-interface.md) — static frontend, process-driven tabs,
   global health header and log view.
5. [Luna.py API reference](luna-py-api.md) — implemented HTTP endpoints,
   freshness, event cursors and parallel `monitor-test` diagnostics.
6. [Generic System page](generic-system-page.md) — identity/resources, timing
   indicator and the separated project adapters.
7. [L260007 thermocouple calibration](l260007-thermocouple.md) — raw history,
   linear drift/noise evaluation, preview and EEPROM persistence in revision 7.

The general diagnostic counter rules remain in
[System Diagnostics](../system-diagnostics.md). Scheduler and ISR constraints
remain in [Realtime Execution](../realtime-execution.md).

## Responsibility boundary

```text
LunaOS target
  fixed monitor services exposed by Process ID
  compact binary records
           |
           | Luna Monitor UART Protocol
           v
Python bridge
  one UART owner
  protocol validation
  bounded in-memory state
  JSON API + static files
           |
           | HTTP/JSON
           v
JavaScript frontend
  presentation
  application-specific tabs
  user interaction
```

The MCU never generates HTML or JSON. The Python process never implements PLC
policy. JavaScript never owns or opens the UART.

## Why this is not DeSAB

The first implementation is a local, directly connected diagnostic and
operating interface. It does not need routing, logical network addresses,
peer discovery, acknowledgement policy or multi-hop topology. Carrying all of
those DeSAB semantics would increase packet and implementation cost without
improving the initial point-to-point use case.

The monitor protocol therefore is **not** a reduced DeSAB profile and must not
reuse DeSAB packet types accidentally. It has its own framing and Process/Sub-ID
namespace. Compatibility is identified by the LunaPLC version carried in the
target heartbeat; there is deliberately no second protocol-version field.

A future bridge may expose monitor services through DeSAB. That change shall
preserve their semantics and the HTTP/JSON contract where practical, while
replacing the point-to-point UART transport. Multi-controller topology belongs
to that later design revision; it is not simulated by the initial protocol.

## Core invariants

1. The interface is optional diagnostics/operation, never a hard realtime
   dependency.
2. Runtime memory and parsing work are bounded; no validated-request queue is
   created by the monitor manager.
3. Monitor services register during setup and the registry is sealed before RUN.
4. An absent, slow or malformed client cannot block an SPS callback.
5. Values have explicit wire encodings; native C++ object layout is never a
   public protocol.
6. Ordinary presentation and unit formatting happen outside the MCU.
7. Live JSON state and logs remain in RAM unless persistence is explicitly
   configured by a separate owner.
8. The frontend is static and depends only on a versioned HTTP/JSON contract.
9. A service advertises capability under its Process ID; it does not provide executable frontend
   code or HTML to the browser.
10. Control/programming extensions require an explicit authorization and
    transactional-safety design before they become available.
